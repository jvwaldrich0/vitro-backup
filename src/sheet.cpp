// SPDX-License-Identifier: GPL-3.0-or-later
#include "sheet.h"
#include "text.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QFontDatabase>
#include <QLocale>
#include <QPainter>
#include <QPdfWriter>
#include <QSaveFile>
#include <functional>

using namespace Qt::StringLiterals;

static QString tr(const char *text) { return QCoreApplication::translate("Sheet", text); }

static QString quoted(const QString &text) // for a shell
{
    QString out = text;
    return u'\'' + out.replace(u'\'', u"'\\''"_s) + u'\'';
}

QStringList Sheet::commands() const
{
    const QString path = Text::name(target.path);
    const QString where = target.kind == Target::Sftp ? u"sftp://"_s + (target.user.isEmpty() ? QString() : target.user + u'@') + target.host + (target.port ? u':' + QString::number(target.port) : QString()) + u'/' + path
        : target.kind == Target::Disk ? tr("/folder/of/the/disk") + (path.isEmpty() ? QString() : u'/' + path) : path;
    return {u"restic -r %1 snapshots"_s.arg(quoted(where)), u"restic -r %1 restore latest --target restored"_s.arg(quoted(where))};
}

void Sheet::paint(QPagedPaintDevice &device) const
{
    QPainter painter(&device);
    const qreal mm = device.logicalDpiY() / 25.4;
    const qreal width = painter.viewport().width();
    qreal y = 0;
    const auto text = [&](const QString &words, qreal points, bool bold = false, bool fixed = false, const QColor &color = Qt::black, qreal inset = 0) {
        QFont font = fixed ? QFontDatabase::systemFont(QFontDatabase::FixedFont) : QFont(painter.font().family());
        font.setPointSizeF(points);
        font.setBold(bold);
        painter.setFont(font);
        painter.setPen(color);
        const QRectF room(inset, y, width - 2 * inset, 100 * mm);
        QRectF used;
        painter.drawText(room, int(Qt::AlignLeft) | int(Qt::TextWrapAnywhere) * fixed | int(Qt::TextWordWrap) * !fixed, words, &used);
        y += used.height();
    };
    const auto head = [&](const QString &words) { y += 7 * mm; text(words, 9, true, false, QColor(0x60, 0x60, 0x60)); y += 1.5 * mm; };
    text(tr("Recovery sheet"), 24, true);
    text(tr("Vitro Backup, %1").arg(computer), 11, false, false, QColor(0x60, 0x60, 0x60));
    y += 5 * mm;
    text(tr("Without the password on this page nobody can open the backups, not even with this program or the original computer. Keep the page away from the computer and from the disk with the backups."), 11);

    head(tr("PASSWORD"));
    QFont fixed = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    fixed.setPointSizeF(20);
    const qreal high = QFontMetricsF(fixed, &device).height() * (QFontMetricsF(fixed, &device).horizontalAdvance(password) > width - 12 * mm ? 2 : 1) + 8 * mm;
    painter.fillRect(QRectF(0, y, width, high), QColor(0xf0, 0xf0, 0xf2));
    const qreal below = y + high;
    y += 4 * mm;
    text(password, 20, true, true, Qt::black, 6 * mm);
    y = below;

    head(tr("WHERE THE BACKUPS ARE"));
    text(target.name(), 12);
    if (target.kind == Target::Disk)
        text(tr("Disk %1").arg(target.source), 9, false, true, QColor(0x60, 0x60, 0x60));

    head(tr("ON ANOTHER COMPUTER, WITH VITRO BACKUP"));
    text(tr("Install restic and Vitro Backup. Choose “Restore from backups that exist”, then the place above, and type the password. It is on github.com/jvwaldrich0/vitro-backup."), 11);
    head(tr("WITHOUT VITRO BACKUP"));
    text(tr("The backups are an ordinary repository of restic (restic.net). It asks for the password:"), 11);
    y += 2 * mm;
    for (const QString &one : commands())
        text(one, 9.5, false, true);
    y += 7 * mm;
    text(QLocale().toString(QDate::currentDate(), QLocale::LongFormat), 9, false, false, QColor(0x60, 0x60, 0x60));
}

QString Sheet::write(const QString &path) const
{
    QByteArray all;
    {
        QBuffer buffer(&all);
        buffer.open(QIODevice::WriteOnly);
        QPdfWriter writer(&buffer);
        writer.setTitle(tr("Recovery sheet"));
        writer.setCreator(u"Vitro Backup"_s);
        writer.setPageSize(QPageSize(QPageSize::A4));
        writer.setPageMargins(QMarginsF(20, 20, 20, 20), QPageLayout::Millimeter);
        paint(writer);
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) || file.write(all) != all.size() || !file.commit())
        return file.errorString();
    return {};
}
