#include "DeviceDialog.h"
#include "AppDialog.h"

#include "ApiClient.h"

#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace {
constexpr int kPageSize = 10;

QString formatTime(const QString &value) {
	if (value.isEmpty()) return QString();
	// 服务端返回 Unix 秒级时间戳，同时兼容 ISO 字符串
	bool ok = false;
	const qint64 seconds = value.toLongLong(&ok);
	if (ok && seconds > 0) {
		return QDateTime::fromSecsSinceEpoch(seconds).toLocalTime()
			.toString(QStringLiteral("yyyy-MM-dd HH:mm"));
	}
	QDateTime dt = QDateTime::fromString(value, Qt::ISODateWithMs);
	if (!dt.isValid()) dt = QDateTime::fromString(value, Qt::ISODate);
	if (!dt.isValid()) return value;
	return dt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}

QString clientLabelOf(const QString &client) {
	if (client == QLatin1String("app")) return QStringLiteral("App");
	if (client == QLatin1String("desktop")) return QStringLiteral("Windows 桌面端");
	return QStringLiteral("网页端");
}

QLabel *makeTag(const QString &text, bool strong, QWidget *parent) {
	auto *tag = new QLabel(text, parent);
	tag->setObjectName(strong ? QStringLiteral("tagStrong") : QStringLiteral("tagPlain"));
	return tag;
}
}  // namespace

DeviceDialog::DeviceDialog(ApiClient *api, QWidget *parent)
	: QDialog(parent), m_api(api) {
	setObjectName(QStringLiteral("deviceDialogRoot"));
	setWindowTitle(QStringLiteral("设备管理"));
	setWindowIcon(QIcon(QStringLiteral(":/icon.png")));
	setMinimumWidth(780);
	resize(960, 390);
	setStyleSheet(QString::fromUtf8(R"(
#deviceDialogRoot { background: #ffffff; }
#dlgTitle { font-size: 18px; font-weight: 700; color: #0b0b0b; }
#countBadge { background: #f6f6f6; border: 1px solid #e3e3e3; border-radius: 12px; color: #0b0b0b; font-size: 12px; padding: 3px 10px; }
#dlgMessage { font-size: 12px; color: #757575; }
#dlgToolBtn { background: #ffffff; border: 1px solid #e3e3e3; border-radius: 12px; color: #0b0b0b; font-size: 12px; font-weight: 600; padding: 6px 12px; }
#dlgToolBtn:hover:enabled { background: #f6f6f6; }
#dlgToolBtn:disabled { color: #b5b5b5; }
#rowsScroll, #rowsHost { background: transparent; border: none; }
#rowCard { background: #fafafa; border: 1px solid #e3e3e3; border-radius: 16px; }
#rowName { font-size: 14px; font-weight: 600; color: #0b0b0b; }
#rowMeta { font-size: 12px; color: #757575; }
#tagPlain { background: #ffffff; border: 1px solid #e3e3e3; border-radius: 10px; color: #757575; font-size: 11px; font-weight: 600; padding: 2px 8px; }
#tagStrong { background: #111111; border: 1px solid #111111; border-radius: 10px; color: #ffffff; font-size: 11px; font-weight: 600; padding: 2px 8px; }
#rowBtn { background: #ffffff; border: 1px solid #e3e3e3; border-radius: 11px; color: #0b0b0b; font-size: 12px; font-weight: 600; padding: 6px 12px; }
#rowBtn:hover:enabled { background: #f0f0f0; }
#rowBtn:disabled { color: #b5b5b5; }
#pagerLine { border-top: 1px solid #e3e3e3; }
#pagerInfo, #pagerPage { font-size: 12px; color: #757575; }
)"));

	auto *root = new QVBoxLayout(this);
	root->setContentsMargins(20, 18, 20, 16);
	root->setSpacing(12);

	// 标题行：已登录的设备 + 数量 + 刷新 / 移除其他设备
	auto *titleRow = new QHBoxLayout();
	titleRow->setSpacing(8);
	auto *title = new QLabel(QStringLiteral("已登录的设备"), this);
	title->setObjectName(QStringLiteral("dlgTitle"));
	m_countBadge = new QLabel(QStringLiteral("0"), this);
	m_countBadge->setObjectName(QStringLiteral("countBadge"));
	m_refreshButton = new QPushButton(QStringLiteral("刷新"), this);
	m_refreshButton->setObjectName(QStringLiteral("dlgToolBtn"));
	m_removeOthersButton = new QPushButton(QStringLiteral("移除其他设备"), this);
	m_removeOthersButton->setObjectName(QStringLiteral("dlgToolBtn"));
	titleRow->addWidget(title);
	titleRow->addStretch(1);
	titleRow->addWidget(m_countBadge);
	titleRow->addWidget(m_refreshButton);
	titleRow->addWidget(m_removeOthersButton);
	root->addLayout(titleRow);

	m_messageLabel = new QLabel(this);
	m_messageLabel->setObjectName(QStringLiteral("dlgMessage"));
	m_messageLabel->setWordWrap(true);
	m_messageLabel->hide();
	root->addWidget(m_messageLabel);

	// 设备卡片列表
	m_scroll = new QScrollArea(this);
	m_scroll->setObjectName(QStringLiteral("rowsScroll"));
	m_scroll->setWidgetResizable(true);
	m_scroll->setFrameShape(QFrame::NoFrame);
	auto *host = new QWidget(m_scroll);
	host->setObjectName(QStringLiteral("rowsHost"));
	m_rowsLayout = new QVBoxLayout(host);
	m_rowsLayout->setContentsMargins(0, 0, 0, 0);
	m_rowsLayout->setSpacing(10);
	m_rowsLayout->addStretch(1);
	m_scroll->setWidget(host);
	root->addWidget(m_scroll, 1);

	// 底部分页条
	auto *pagerLine = new QFrame(this);
	pagerLine->setObjectName(QStringLiteral("pagerLine"));
	pagerLine->setFixedHeight(1);
	root->addWidget(pagerLine);
	auto *pagerRow = new QHBoxLayout();
	pagerRow->setContentsMargins(0, 0, 0, 0);
	pagerRow->setSpacing(8);
	m_pagerInfo = new QLabel(QStringLiteral("共 0 条"), this);
	m_pagerInfo->setObjectName(QStringLiteral("pagerInfo"));
	m_prevButton = new QPushButton(QStringLiteral("上一页"), this);
	m_prevButton->setObjectName(QStringLiteral("dlgToolBtn"));
	m_pagerPage = new QLabel(QStringLiteral("1 / 1"), this);
	m_pagerPage->setObjectName(QStringLiteral("pagerPage"));
	m_pagerPage->setAlignment(Qt::AlignCenter);
	m_nextButton = new QPushButton(QStringLiteral("下一页"), this);
	m_nextButton->setObjectName(QStringLiteral("dlgToolBtn"));
	pagerRow->addWidget(m_pagerInfo);
	pagerRow->addStretch(1);
	pagerRow->addWidget(m_prevButton);
	pagerRow->addWidget(m_pagerPage);
	pagerRow->addWidget(m_nextButton);
	root->addLayout(pagerRow);

	connect(m_refreshButton, &QPushButton::clicked, this, [this] { load(m_page); });
	connect(m_removeOthersButton, &QPushButton::clicked, this, &DeviceDialog::revokeOthers);
	connect(m_prevButton, &QPushButton::clicked, this, [this] { load(m_page - 1); });
	connect(m_nextButton, &QPushButton::clicked, this, [this] { load(m_page + 1); });

	load(1);
}

QWidget *DeviceDialog::createRowWidget(const SessionRow &row) {
	auto *card = new QWidget(m_scroll);
	card->setObjectName(QStringLiteral("rowCard"));
	auto *h = new QHBoxLayout(card);
	h->setContentsMargins(14, 12, 14, 12);
	h->setSpacing(12);

	auto *main = new QVBoxLayout();
	main->setSpacing(6);
	auto *titleLine = new QHBoxLayout();
	titleLine->setSpacing(8);
	auto *name = new QLabel(row.device.isEmpty() ? QStringLiteral("未知设备") : row.device, card);
	name->setObjectName(QStringLiteral("rowName"));
	titleLine->addWidget(name);
	if (!row.username.isEmpty()) titleLine->addWidget(makeTag(row.username, false, card));
	if (row.current) titleLine->addWidget(makeTag(QStringLiteral("当前设备"), true, card));
	titleLine->addStretch(1);
	main->addLayout(titleLine);

	auto *metaLine = new QHBoxLayout();
	metaLine->setSpacing(10);
	metaLine->addWidget(makeTag(clientLabelOf(row.client), false, card));
	auto *lastLabel = new QLabel(card);
	lastLabel->setObjectName(QStringLiteral("rowMeta"));
	const QString last = formatTime(row.lastActiveAt.isEmpty() ? row.createdAt : row.lastActiveAt);
	lastLabel->setText(last.isEmpty() ? QString() : QStringLiteral("最近登录 %1").arg(last));
	metaLine->addWidget(lastLabel);
	auto *expiresLabel = new QLabel(card);
	expiresLabel->setObjectName(QStringLiteral("rowMeta"));
	const QString expires = formatTime(row.expiresAt);
	expiresLabel->setText(expires.isEmpty() ? QString() : QStringLiteral("有效至 %1").arg(expires));
	metaLine->addWidget(expiresLabel);
	metaLine->addStretch(1);
	main->addLayout(metaLine);
	h->addLayout(main, 1);

	if (!row.current) {
		auto *removeBtn = new QPushButton(QStringLiteral("移除"), card);
		removeBtn->setObjectName(QStringLiteral("rowBtn"));
		connect(removeBtn, &QPushButton::clicked, this, [this, row] { revoke(row.id, row.device); });
		h->addWidget(removeBtn, 0, Qt::AlignVCenter);
	}
	return card;
}

void DeviceDialog::renderRows() {
	while (m_rowsLayout->count() > 1) {
		QLayoutItem *item = m_rowsLayout->takeAt(0);
		if (QWidget *w = item->widget()) w->deleteLater();
		delete item;
	}
	if (m_rows.isEmpty()) {
		auto *empty = new QLabel(QStringLiteral("暂无已登录设备"), m_scroll);
		empty->setObjectName(QStringLiteral("rowMeta"));
		empty->setAlignment(Qt::AlignCenter);
		empty->setMinimumHeight(120);
		m_rowsLayout->insertWidget(0, empty);
		return;
	}
	int index = 0;
	for (const auto &row : m_rows) {
		m_rowsLayout->insertWidget(index++, createRowWidget(row));
	}
}

void DeviceDialog::setBusy(bool busy) {
	m_busy = busy;
	m_refreshButton->setEnabled(!busy);
	m_removeOthersButton->setEnabled(!busy);
	m_prevButton->setEnabled(!busy && m_page > 1);
	m_nextButton->setEnabled(!busy && m_page < m_totalPages);
}

void DeviceDialog::updatePager() {
	m_countBadge->setText(QString::number(m_total));
	m_pagerInfo->setText(QStringLiteral("共 %1 条").arg(m_total));
	m_pagerPage->setText(QStringLiteral("%1 / %2").arg(m_page).arg(m_totalPages));
	m_removeOthersButton->setVisible(m_total > 1);
	m_prevButton->setEnabled(!m_busy && m_page > 1);
	m_nextButton->setEnabled(!m_busy && m_page < m_totalPages);
}

void DeviceDialog::load(int page) {
	if (m_busy) return;
	const int requestedPage = qMax(1, page);
	setBusy(true);
	m_messageLabel->hide();
	QPointer<DeviceDialog> guard(this);
	m_api->getSessions(requestedPage, kPageSize, [this, guard, requestedPage](const ApiClient::Result &result) {
		if (!guard) return;
		setBusy(false);
		if (!result.ok) {
			m_messageLabel->setText(QStringLiteral("加载失败：") + result.error);
			m_messageLabel->show();
			return;
		}
		const int totalPages = qMax(1, result.data.value(QStringLiteral("total_pages")).toInt());
		if (requestedPage > totalPages) {
			load(totalPages);
			return;
		}
		m_page = result.data.value(QStringLiteral("page")).toInt(requestedPage);
		m_total = result.data.value(QStringLiteral("total")).toInt();
		m_totalPages = totalPages;
		m_rows.clear();
		const auto sessions = result.data.value(QStringLiteral("sessions")).toArray();
		for (const auto &value : sessions) {
			const QJsonObject obj = value.toObject();
			SessionRow row;
			row.id = obj.value(QStringLiteral("id")).toString();
			if (row.id.isEmpty()) continue;
			row.device = obj.value(QStringLiteral("device")).toString();
			row.client = obj.value(QStringLiteral("client")).toString();
			row.username = obj.value(QStringLiteral("username")).toString();
			row.ip = obj.value(QStringLiteral("ip")).toString();
			row.createdAt = obj.value(QStringLiteral("created_at")).toVariant().toString();
			row.lastActiveAt = obj.value(QStringLiteral("last_active_at")).toVariant().toString();
			row.expiresAt = obj.value(QStringLiteral("expires_at")).toVariant().toString();
			row.current = obj.value(QStringLiteral("current")).toBool();
			m_rows.push_back(row);
		}
		renderRows();
		updatePager();
	});
}

void DeviceDialog::revoke(const QString &sessionId, const QString &deviceName) {
	if (m_busy) return;
	const QString tip = QStringLiteral("确定移除设备「%1」吗？\n该设备的登录状态会立即失效，剪贴板记录会一并删除（同名设备仍有其他登录时保留）。")
							.arg(deviceName);
	if (!AppDialog::confirm(this, QStringLiteral("移除设备"), tip, QStringLiteral("移除"), true)) return;

	setBusy(true);
	QPointer<DeviceDialog> guard(this);
	m_api->revokeSession(sessionId, [this, guard](const ApiClient::Result &result) {
		if (!guard) return;
		setBusy(false);
		if (!result.ok) {
			m_messageLabel->setText(QStringLiteral("移除失败：") + result.error);
			m_messageLabel->show();
			return;
		}
		emit devicesChanged();
		m_messageLabel->setText(QStringLiteral("已移除设备；删除会话 %1 个，剪贴板记录 %2 条")
									.arg(result.data.value(QStringLiteral("deleted")).toInt())
									.arg(result.data.value(QStringLiteral("clipboard_deleted")).toInt()));
		m_messageLabel->show();
		load(m_page);
	});
}

void DeviceDialog::revokeOthers() {
	if (m_busy) return;
	const int others = qMax(0, m_total - 1);
	if (!AppDialog::confirm(
			this, QStringLiteral("移除其他设备"),
			QStringLiteral("确定移除除当前设备外的全部 %1 个已登录设备吗？它们的登录状态会立即失效，剪贴板记录也会一并删除。").arg(others),
			QStringLiteral("全部移除"), true))
		return;

	setBusy(true);
	QPointer<DeviceDialog> guard(this);
	m_api->revokeOtherSessions([this, guard](const ApiClient::Result &result) {
		if (!guard) return;
		setBusy(false);
		if (!result.ok) {
			m_messageLabel->setText(QStringLiteral("移除失败：") + result.error);
			m_messageLabel->show();
			return;
		}
		emit devicesChanged();
		m_messageLabel->setText(QStringLiteral("已移除其他设备；删除会话 %1 个，剪贴板记录 %2 条")
									.arg(result.data.value(QStringLiteral("deleted")).toInt())
									.arg(result.data.value(QStringLiteral("clipboard_deleted")).toInt()));
		m_messageLabel->show();
		load(1);
	});
}
