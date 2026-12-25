// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <openssl/core_names.h>
#include <openssl/evp.h>
#include <openssl/params.h>
#include <openssl/rand.h>

// Writes a repository in the format of restic by hand, so that it can hold what restic itself would never write:
// names with "..", two entries with one name, folders without end. Only for the tests.
class Forge
{
public:
    Forge(const QString &folder, const QByteArray &password) : m_folder(folder)
    {
        for (const char *sub : {"keys", "data", "index", "snapshots", "locks"})
            QDir().mkpath(folder + u'/' + QString::fromLatin1(sub));
        m_cipher = random(32), m_k = random(16), m_r = random(16);
        const QByteArray salt = random(64);
        QByteArray user(64, 0);
        EVP_PBE_scrypt(password.constData(), size_t(password.size()), bytes(salt), size_t(salt.size()), 1024, 8, 1, 1 << 26, reinterpret_cast<uchar *>(user.data()), 64);
        const QByteArray master = json({{"mac", QJsonObject{{"k", b64(m_k)}, {"r", b64(m_r)}}}, {"encrypt", b64(m_cipher)}});
        store("keys", json({{"hostname", "elsewhere"}, {"username", "x"}, {"kdf", "scrypt"}, {"N", 1024}, {"r", 8}, {"p", 1}, {"created", "2026-01-01T00:00:00Z"}, {"data", b64(seal(master, user.left(32), user.mid(32, 16), user.mid(48, 16)))}, {"salt", b64(salt)}}));
        write("config", seal(json({{"version", 1}, {"id", QString::fromLatin1(random(32).toHex())}, {"chunker_polynomial", "25b468838dcb75"}})));
    }
    QString file(const QByteArray &content) { return blob(content, "data"); }
    QString tree(const QJsonArray &nodes) { return blob(QJsonDocument(QJsonObject{{"nodes", nodes}}).toJson(QJsonDocument::Compact) + '\n', "tree"); }
    static QJsonObject node(const QString &name, const QString &type, QJsonObject more = {}) // name: as Go quotes it
    {
        more["name"] = name;
        more["type"] = type;
        for (const char *time : {"mtime", "atime", "ctime"})
            if (!more.contains(QLatin1StringView(time)))
                more[QLatin1StringView(time)] = "2026-01-01T00:00:00Z";
        more["mode"] = more["mode"].toDouble(type == QLatin1StringView("dir") ? 2147484141 : type == QLatin1StringView("symlink") ? 134218239 : 420);
        more["uid"] = more["gid"] = 1000;
        if (!more.contains("content"))
            more["content"] = QJsonValue::Null;
        return more;
    }
    void snapshot(const QString &tree, const QString &path, const QString &time = QStringLiteral("2026-01-01T00:00:00Z"))
    {
        // all blobs in one pack
        QByteArray pack, header;
        QJsonArray list;
        for (const Blob &blob : std::as_const(m_blobs)) {
            const QByteArray sealed = seal(blob.content);
            header += char(blob.type == "tree");
            for (int shift = 0; shift < 32; shift += 8)
                header += char(sealed.size() >> shift);
            header += QByteArray::fromHex(blob.id.toLatin1());
            list << QJsonObject{{"id", blob.id}, {"type", QString::fromLatin1(blob.type)}, {"offset", pack.size()}, {"length", sealed.size()}};
            pack += sealed;
        }
        header = seal(header);
        pack += header;
        for (int shift = 0; shift < 32; shift += 8)
            pack += char(header.size() >> shift);
        const QString id = sum(pack);
        write("data/" + id.left(2) + '/' + id, pack);
        store("index", seal(json({{"packs", QJsonArray{QJsonObject{{"id", id}, {"blobs", list}}}}})));
        store("snapshots", seal(json({{"time", time}, {"tree", tree}, {"paths", QJsonArray{path}}, {"hostname", "elsewhere"}, {"username", "x"}})));
    }

private:
    struct Blob {
        QString id;
        QByteArray content, type;
    };
    static const uchar *bytes(const QByteArray &a) { return reinterpret_cast<const uchar *>(a.constData()); }
    static QByteArray random(int size) { QByteArray out(size, 0); RAND_bytes(reinterpret_cast<uchar *>(out.data()), size); return out; }
    static QString b64(const QByteArray &a) { return QString::fromLatin1(a.toBase64()); }
    static QByteArray json(const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }
    static QString sum(const QByteArray &a) { return QString::fromLatin1(QCryptographicHash::hash(a, QCryptographicHash::Sha256).toHex()); }
    QString blob(const QByteArray &content, const QByteArray &type) { m_blobs.append({sum(content), content, type}); return m_blobs.last().id; }
    void store(const QString &kind, const QByteArray &content) { write(kind + '/' + sum(content), content); }
    void write(const QString &name, const QByteArray &content)
    {
        QDir().mkpath(QFileInfo(m_folder + '/' + name).path());
        QFile file(m_folder + '/' + name);
        if (file.open(QIODevice::WriteOnly))
            file.write(content);
    }
    QByteArray seal(const QByteArray &plain) const { return seal(plain, m_cipher, m_k, m_r); }
    static QByteArray seal(const QByteArray &plain, const QByteArray &cipher, const QByteArray &k, const QByteArray &r)
    { // AES-256-CTR, then Poly1305-AES
        const QByteArray iv = random(16);
        QByteArray out(plain.size(), 0), pad(16, 0), mac(16, 0);
        int n = 0;
        EVP_CIPHER_CTX *c = EVP_CIPHER_CTX_new();
        EVP_EncryptInit_ex(c, EVP_aes_256_ctr(), nullptr, bytes(cipher), bytes(iv));
        EVP_EncryptUpdate(c, reinterpret_cast<uchar *>(out.data()), &n, bytes(plain), int(plain.size()));
        EVP_CIPHER_CTX_reset(c);
        EVP_EncryptInit_ex(c, EVP_aes_128_ecb(), nullptr, bytes(k), nullptr);
        EVP_CIPHER_CTX_set_padding(c, 0);
        EVP_EncryptUpdate(c, reinterpret_cast<uchar *>(pad.data()), &n, bytes(iv), 16);
        EVP_CIPHER_CTX_free(c);
        EVP_MAC *poly = EVP_MAC_fetch(nullptr, "POLY1305", nullptr);
        EVP_MAC_CTX *m = EVP_MAC_CTX_new(poly);
        const QByteArray key = r + pad;
        size_t size = 16;
        EVP_MAC_init(m, bytes(key), 32, nullptr);
        EVP_MAC_update(m, bytes(out), size_t(out.size()));
        EVP_MAC_final(m, reinterpret_cast<uchar *>(mac.data()), &size, 16);
        EVP_MAC_CTX_free(m);
        EVP_MAC_free(poly);
        return iv + out + mac;
    }

    const QString m_folder;
    QByteArray m_cipher, m_k, m_r;
    QList<Blob> m_blobs;
};
