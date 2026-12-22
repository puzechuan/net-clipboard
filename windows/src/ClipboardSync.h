#pragma once

#include "ApiClient.h"
#include "ClipItem.h"

#include <QObject>
#include <QString>
#include <QTimer>

class QClipboard;

// 双向同步引擎：
//  - 本机剪贴板变化（防抖 + 去重）→ POST /api/clipboard
//  - 定时 GET /api/clipboard?after=<id> → 有新内容时写回本机剪贴板
// 用「远端写回时间戳 + 内容」打断「写回又触发上传」的回环，避免把别的设备的内容
// 又当成桌面端本机内容上传回去。
class ClipboardSync : public QObject {
	Q_OBJECT
public:
	explicit ClipboardSync(ApiClient *api, QObject *parent = nullptr);

	void start();
	void stop();
	void reloadSettings();
	void refreshNow();
	bool isRunning() const { return m_running; }

	// 手动把一段文本推送到云端（工具栏「推送当前剪贴板」）
	void pushText(const QString &text);
	// 把某条历史内容写回本机剪贴板（不触发上传）
	void applyToLocalClipboard(const QString &text);

signals:
	void statusChanged(const QString &text);
	void errorOccurred(const QString &text);
	void itemReceived(const ClipItem &item);
	void itemUploaded(const ClipItem &item);

private:
	void onClipboardChanged();
	void onDebounce();
	void poll();
	void handleLatest(const ApiClient::Result &result);
	void doPush(const QString &text);
	void updateLastSeen(qint64 id);

	ApiClient *m_api;
	QClipboard *m_clipboard;
	QTimer m_debounce;
	QTimer m_poll;
	QString m_pendingText;
	QString m_queuedText;
	QString m_ignoreText;
	QString m_lastUploadedText;
	QString m_remoteWriteText;   // 最近一次由远端内容写回本机剪贴板的文本
	qint64 m_remoteWriteAtMs = 0; // 写回时间戳（毫秒），用于识别回环
	qint64 m_lastSeenId = 0;
	bool m_running = false;
	bool m_polling = false;
	bool m_pushing = false;
	bool m_firstPoll = true;
};
