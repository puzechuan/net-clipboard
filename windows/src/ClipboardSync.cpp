#include "ClipboardSync.h"

#include "AppSettings.h"

#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>
#include <QUuid>

namespace {
// 远端内容写回本机剪贴板后，Windows 可能延迟发出多次 dataChanged。
// 该时间窗内再次读到相同文本视为回环，不再上传。
constexpr qint64 ECHO_GUARD_MS = 3000;
}

ClipboardSync::ClipboardSync(ApiClient *api, QObject *parent)
	: QObject(parent), m_api(api), m_clipboard(QGuiApplication::clipboard()) {
	m_debounce.setSingleShot(true);
	m_debounce.setInterval(500);
	connect(&m_debounce, &QTimer::timeout, this, &ClipboardSync::onDebounce);
	connect(&m_poll, &QTimer::timeout, this, &ClipboardSync::poll);
	connect(m_clipboard, &QClipboard::dataChanged, this, &ClipboardSync::onClipboardChanged);
}

void ClipboardSync::start() {
	if (m_running) return;
	m_running = true;
	m_firstPoll = true;
	m_lastSeenId = AppSettings::instance().lastSeenId();
	m_lastUploadedText.clear();
	m_ignoreText.clear();
	m_remoteWriteText.clear();
	m_remoteWriteAtMs = 0;
	reloadSettings();
	emit statusChanged(QStringLiteral("自动同步已开启"));
	poll();
}

void ClipboardSync::stop() {
	m_running = false;
	m_poll.stop();
	m_debounce.stop();
	m_queuedText.clear();
	m_pendingText.clear();
	emit statusChanged(QStringLiteral("自动同步已暂停"));
}

void ClipboardSync::reloadSettings() {
	const auto &settings = AppSettings::instance();
	m_poll.setInterval(settings.pollSeconds() * 1000);
	if (m_running) m_poll.start();
}

void ClipboardSync::refreshNow() { poll(); }

void ClipboardSync::updateLastSeen(qint64 id) {
	if (id <= m_lastSeenId) return;
	m_lastSeenId = id;
	AppSettings::instance().setLastSeenId(id);
}

void ClipboardSync::onClipboardChanged() {
	if (!m_running || !AppSettings::instance().autoUpload()) return;
	const QString text = m_clipboard->text();
	if (text.isEmpty()) return;

	// 用远端写回时间戳判定回环：延迟到达的多次 dataChanged 也能拦住，
	// 避免把手机端刚同步过来的内容又从桌面端上传一遍（导致记录来源变成电脑）。
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	if (!m_remoteWriteText.isEmpty() && text == m_remoteWriteText &&
		m_remoteWriteAtMs > 0 && now - m_remoteWriteAtMs <= ECHO_GUARD_MS) {
		m_ignoreText.clear();
		return;
	}

	// 自己写入剪贴板导致的 dataChanged，直接吞掉
	if (!m_ignoreText.isEmpty() && text == m_ignoreText) {
		m_ignoreText.clear();
		return;
	}
	if (text == m_lastUploadedText) return;
	const int maxLength = AppSettings::instance().maxContentLength();
	if (text.length() > maxLength) {
		emit errorOccurred(QStringLiteral("内容超过 %1 字符，未上传").arg(maxLength));
		return;
	}
	m_pendingText = text;
	m_debounce.start();
}

void ClipboardSync::onDebounce() {
	if (!m_running || m_pendingText.isEmpty()) return;
	const QString text = m_pendingText;
	m_pendingText.clear();
	doPush(text);
}

void ClipboardSync::pushText(const QString &text) {
	if (text.isEmpty()) {
		emit errorOccurred(QStringLiteral("本机剪贴板为空"));
		return;
	}
	const int maxLength = AppSettings::instance().maxContentLength();
	if (text.length() > maxLength) {
		emit errorOccurred(QStringLiteral("内容超过 %1 字符，未上传").arg(maxLength));
		return;
	}
	doPush(text);
}

void ClipboardSync::doPush(const QString &text) {
	if (m_pushing) {
		m_queuedText = text;
		return;
	}
	m_pushing = true;
	emit statusChanged(QStringLiteral("正在上传…"));
	const QString clientId = QUuid::createUuid().toString(QUuid::WithoutBraces);
	m_api->pushClip(text, AppSettings::instance().deviceName(), AppSettings::instance().deviceId(), clientId,
					[this, text](const ApiClient::Result &result) {
						m_pushing = false;
						if (!result.ok) {
							emit errorOccurred(QStringLiteral("上传失败：") + result.error);
						} else {
							m_lastUploadedText = text;
							const ClipItem item = ClipItem::fromJson(result.data.value(QStringLiteral("item")).toObject());
							if (item.id > 0) {
								updateLastSeen(item.id);
								emit itemUploaded(item);
							}
							emit statusChanged(result.data.value(QStringLiteral("duplicate")).toBool()
												   ? QStringLiteral("内容已存在，未重复上传")
												   : QStringLiteral("已上传本机剪贴板"));
						}
						if (!m_queuedText.isEmpty()) {
							const QString next = m_queuedText;
							m_queuedText.clear();
							doPush(next);
						}
					});
}

void ClipboardSync::poll() {
	if (!m_running || m_polling) return;
	m_polling = true;
	m_api->getLatest(m_lastSeenId, [this](const ApiClient::Result &result) {
		m_polling = false;
		if (!m_running) return;
		if (!result.ok) {
			emit errorOccurred(QStringLiteral("同步失败：") + result.error);
			return;
		}
		handleLatest(result);
	});
}

void ClipboardSync::handleLatest(const ApiClient::Result &result) {
	const QJsonObject obj = result.data.value(QStringLiteral("item")).toObject();
	if (obj.isEmpty()) return;

	const ClipItem item = ClipItem::fromJson(obj);
	const bool isNew = item.id > m_lastSeenId;
	if (isNew) {
		updateLastSeen(item.id);
		emit itemReceived(item);
	}

	// 启动后的首次轮询只建立基线，不覆盖用户当前的本机剪贴板
	const bool first = m_firstPoll;
	m_firstPoll = false;
	if (first || result.data.value(QStringLiteral("unchanged")).toBool()) return;
	if (!AppSettings::instance().autoDownload()) return;
	if (item.content == m_lastUploadedText || item.content.isEmpty()) return;
	if (m_clipboard->text() == item.content) return;

	applyToLocalClipboard(item.content);
	emit statusChanged(QStringLiteral("已接收来自 %1 的内容")
						   .arg(item.device.isEmpty() ? QStringLiteral("其他设备") : item.device));
}

void ClipboardSync::applyToLocalClipboard(const QString &text) {
	m_ignoreText = text;
	m_lastUploadedText = text;
	m_remoteWriteText = text;
	m_remoteWriteAtMs = QDateTime::currentMSecsSinceEpoch();
	m_clipboard->setText(text);
}
