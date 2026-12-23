#include "DeviceDialog.h"

#include "ApiClient.h"

#include <QHBoxLayout>
#include <QIcon>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QVBoxLayout>

DeviceDialog::DeviceDialog(ApiClient *api, QWidget *parent)
	: QDialog(parent), m_api(api) {
	setWindowTitle(QStringLiteral("设备管理"));
	setWindowIcon(QIcon(QStringLiteral(":/icon.png")));
	setMinimumWidth(560);

	auto *root = new QVBoxLayout(this);
	m_hint = new QLabel(QStringLiteral("正在加载设备…"), this);
	m_hint->setWordWrap(true);
	m_list = new QListWidget(this);
	m_list->setAlternatingRowColors(true);
	root->addWidget(m_hint);
	root->addWidget(m_list, 1);

	auto *buttons = new QHBoxLayout();
	m_refreshButton = new QPushButton(QStringLiteral("刷新"), this);
	m_removeButton = new QPushButton(QStringLiteral("移除选中设备"), this);
	m_removeOthersButton = new QPushButton(QStringLiteral("移除其他全部设备"), this);
	auto *closeButton = new QPushButton(QStringLiteral("关闭"), this);
	buttons->addWidget(m_refreshButton);
	buttons->addWidget(m_removeButton);
	buttons->addWidget(m_removeOthersButton);
	buttons->addStretch(1);
	buttons->addWidget(closeButton);
	root->addLayout(buttons);

	connect(m_refreshButton, &QPushButton::clicked, this, &DeviceDialog::load);
	connect(m_removeButton, &QPushButton::clicked, this, &DeviceDialog::revokeSelected);
	connect(m_removeOthersButton, &QPushButton::clicked, this, &DeviceDialog::revokeOthers);
	connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
	connect(m_list, &QListWidget::currentItemChanged, this, [this] { updateButtons(); });

	load();
}

void DeviceDialog::setBusy(bool busy) {
	m_busy = busy;
	m_refreshButton->setEnabled(!busy);
	m_removeButton->setEnabled(!busy);
	m_removeOthersButton->setEnabled(!busy);
	if (!busy) updateButtons();
}

void DeviceDialog::updateButtons() {
	if (m_busy) return;
	auto *row = m_list->currentItem();
	bool removable = false;
	if (row) {
		const QString id = row->data(Qt::UserRole).toString();
		for (const auto &item : m_rows) {
			if (item.id == id) { removable = !item.current; break; }
		}
	}
	m_removeButton->setEnabled(removable);
}

void DeviceDialog::load() {
	if (m_busy) return;
	setBusy(true);
	m_hint->setText(QStringLiteral("正在加载设备…"));
	QPointer<DeviceDialog> guard(this);
	m_api->getSessions(1, 50, [this, guard](const ApiClient::Result &result) {
		if (!guard) return;
		setBusy(false);
		if (!result.ok) {
			m_hint->setText(QStringLiteral("加载失败：") + result.error);
			return;
		}
		m_rows.clear();
		m_list->clear();
		const auto sessions = result.data.value(QStringLiteral("sessions")).toArray();
		for (const auto &value : sessions) {
			const QJsonObject obj = value.toObject();
			SessionRow row;
			row.id = obj.value(QStringLiteral("id")).toString();
			if (row.id.isEmpty()) continue;
			row.device = obj.value(QStringLiteral("device")).toString();
			row.client = obj.value(QStringLiteral("client")).toString();
			row.ip = obj.value(QStringLiteral("ip")).toString();
			row.createdAt = obj.value(QStringLiteral("created_at")).toString();
			row.lastActiveAt = obj.value(QStringLiteral("last_active_at")).toString();
			row.current = obj.value(QStringLiteral("current")).toBool();
			m_rows.push_back(row);

			auto *item = new QListWidgetItem(m_list);
			item->setText(QStringLiteral("%1%2\n%3 · %4 · 最近登录 %5")
							  .arg(row.device.isEmpty() ? QStringLiteral("未命名设备") : row.device,
								   row.current ? QStringLiteral("（本机）") : QString(),
								   row.client.isEmpty() ? QStringLiteral("未知客户端") : row.client,
								   row.ip.isEmpty() ? QStringLiteral("无 IP") : row.ip,
								   row.lastActiveAt.isEmpty() ? row.createdAt : row.lastActiveAt));
			item->setData(Qt::UserRole, row.id);
			m_list->addItem(item);
		}
		if (m_rows.isEmpty()) m_hint->setText(QStringLiteral("当前没有已登录设备"));
		else m_hint->setText(QStringLiteral("共 %1 台已登录设备。移除设备后，该设备的剪贴板记录会一并删除（同名设备仍有其他登录时保留）。")
								.arg(m_rows.size()));
		updateButtons();
	});
}

void DeviceDialog::revokeSelected() {
	if (m_busy) return;
	auto *row = m_list->currentItem();
	if (!row) return;
	const QString id = row->data(Qt::UserRole).toString();
	SessionRow target;
	for (const auto &item : m_rows) {
		if (item.id == id) { target = item; break; }
	}
	if (target.id.isEmpty() || target.current) return;

	const QString tip = QStringLiteral("确定移除设备「%1」吗？\n该设备的登录状态会立即失效，剪贴板记录会一并删除（同名设备仍有其他登录时保留）。")
							.arg(target.device);
	if (QMessageBox::question(this, QStringLiteral("移除设备"), tip) != QMessageBox::Yes) return;

	setBusy(true);
	QPointer<DeviceDialog> guard(this);
	m_api->revokeSession(id, [this, guard](const ApiClient::Result &result) {
		if (!guard) return;
		setBusy(false);
		if (!result.ok) {
			m_hint->setText(QStringLiteral("移除失败：") + result.error);
			return;
		}
		emit devicesChanged();
		m_hint->setText(QStringLiteral("已移除设备；删除会话 %1 个，剪贴板记录 %2 条")
							.arg(result.data.value(QStringLiteral("deleted")).toInt())
							.arg(result.data.value(QStringLiteral("clipboard_deleted")).toInt()));
		load();
	});
}

void DeviceDialog::revokeOthers() {
	if (m_busy) return;
	if (QMessageBox::question(this, QStringLiteral("移除其他设备"),
							  QStringLiteral("确定移除除本机以外的全部已登录设备吗？\n这些设备的剪贴板记录会一并删除（同名设备仍有其他登录时保留）。"))
		!= QMessageBox::Yes)
		return;

	setBusy(true);
	QPointer<DeviceDialog> guard(this);
	m_api->revokeOtherSessions([this, guard](const ApiClient::Result &result) {
		if (!guard) return;
		setBusy(false);
		if (!result.ok) {
			m_hint->setText(QStringLiteral("移除失败：") + result.error);
			return;
		}
		emit devicesChanged();
		m_hint->setText(QStringLiteral("已移除其他设备；删除会话 %1 个，剪贴板记录 %2 条")
							.arg(result.data.value(QStringLiteral("deleted")).toInt())
							.arg(result.data.value(QStringLiteral("clipboard_deleted")).toInt()));
		load();
	});
}
