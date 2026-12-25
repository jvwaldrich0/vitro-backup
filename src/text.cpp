// SPDX-License-Identifier: GPL-3.0-or-later
#include "text.h"

#include <QLocale>

using namespace Qt::StringLiterals;

QString Text::name(const QByteArray &bytes)
{
    const QString text = QString::fromUtf8(bytes); // what isn't UTF-8 becomes U+FFFD
    QString out;
    out.reserve(text.size());
    for (const QChar one : text) {
        const char16_t c = one.unicode();
        if (c < 0x20)
            out += QChar(0x2400 + c); // ␊
        else if (c == 0x7f)
            out += QChar(0x2421);
        else if ((c >= 0x80 && c < 0xa0) || c == 0xad || c == 0x61c || c == 0x180e || c == 0x200b || c == 0x200e || c == 0x200f || (c >= 0x2028 && c <= 0x202e) || (c >= 0x2060 && c <= 0x206f) || c == 0xfeff || (c >= 0xfff0 && c < 0xfffc))
            out += u"<U+%1>"_s.arg(uint(c), 4, 16, QChar(u'0')).toUpper();
        else
            out += one;
    }
    return out;
}

QString Text::size(qint64 bytes)
{
    double part = double(bytes);
    while (part >= 1000)
        part /= 1000;
    return QLocale().formattedDataSize(bytes, bytes < 1000 || part >= 10 ? 0 : 1, QLocale::DataSizeSIFormat);
}

QByteArray Text::unquote(const QString &quoted)
{
    QByteArray out;
    const QByteArray in = quoted.toUtf8();
    for (qsizetype i = 0; i < in.size(); ++i) {
        if (in[i] != '\\' || i + 1 >= in.size()) {
            out += in[i];
            continue;
        }
        const char kind = in[++i];
        const int digits = kind == 'x' ? 2 : kind == 'u' ? 4 : kind == 'U' ? 8 : 0;
        if (digits) {
            const uint value = in.mid(i + 1, digits).toUInt(nullptr, 16);
            if (kind == 'x')
                out += char(value);
            else
                out += QString::fromUcs4(reinterpret_cast<const char32_t *>(&value), 1).toUtf8();
            i += digits;
            continue;
        }
        switch (kind) {
        case 'a': out += '\a'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'v': out += '\v'; break;
        default: out += kind;
        }
    }
    return out;
}

QByteArray Text::lossy(const QByteArray &bytes)
{
    QByteArray out;
    for (qsizetype i = 0; i < bytes.size();) {
        const uchar c = uchar(bytes[i]);
        const int more = c < 0x80 ? 0 : c >= 0xc2 && c <= 0xdf ? 1 : c >= 0xe0 && c <= 0xef ? 2 : c >= 0xf0 && c <= 0xf4 ? 3 : -1;
        bool good = more >= 0 && i + more < bytes.size();
        for (int k = 1; good && k <= more; ++k) {
            const uchar d = uchar(bytes[i + k]);
            const uchar low = k > 1 ? 0x80 : c == 0xe0 ? 0xa0 : c == 0xf0 ? 0x90 : 0x80, high = k > 1 ? 0xbf : c == 0xed ? 0x9f : c == 0xf4 ? 0x8f : 0xbf;
            good = d >= low && d <= high;
        }
        if (good) {
            out += bytes.sliced(i, more + 1);
            i += more + 1;
        } else {
            out += "\xef\xbf\xbd";
            ++i;
        }
    }
    return out;
}

QByteArray Text::literal(const QByteArray &path)
{
    QByteArray out;
    for (const char c : path) {
        if (c == '\\' || c == '*' || c == '?' || c == '[' || c == ']')
            out += '\\';
        out += c;
    }
    return out;
}

QString Text::pack(const QByteArray &path) { return QString::fromLatin1(path.toPercentEncoding("/")); }
QByteArray Text::unpack(const QString &packed) { return QByteArray::fromPercentEncoding(packed.toLatin1()); }
