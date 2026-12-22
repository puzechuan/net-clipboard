#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QString>

// 后端 publicClip() 返回的单条剪贴板记录
struct ClipItem {
	qint64 id = 0;
	QString content;
	QString contentType;
	QString source;
	QString device;
	QString createdAt;

	static ClipItem fromJson(const QJsonObject &o) {
		ClipItem item;
		item.id = static_cast<qint64>(o.value("id").toDouble());
		item.content = o.value("content").toString();
		item.contentType = o.value("content_type").toString("text/plain");
		item.source = o.value("source").toString();
		item.device = o.value("device").toString();
		item.createdAt = o.value("created_at").toString();
		return item;
	}

	QString preview(int maxLength = 48) const {
		QString text = content.simplified();
		return text.length() > maxLength ? text.left(maxLength) + QStringLiteral("…") : text;
	}

	QString timeLabel() const {
		// created_at 形如 2026-12-22T12:34:56.789Z，转成便于阅读的本地时间
		QDateTime dt = QDateTime::fromString(createdAt, Qt::ISODateWithMs);
		if (!dt.isValid()) dt = QDateTime::fromString(createdAt, Qt::ISODate);
		if (!dt.isValid()) return createdAt;
		return dt.toLocalTime().toString(QStringLiteral("MM-dd hh:mm:ss"));
	}
};
