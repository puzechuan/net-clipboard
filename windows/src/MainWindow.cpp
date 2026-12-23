#include "MainWindow.h"

#include "ApiClient.h"
#include "AppSettings.h"
#include "ClipboardSync.h"
#include "DeviceDialog.h"
#include "LoginDialog.h"
#include "SettingsDialog.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QDateTime>
#include <QFile>
#include <QFileDialog>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMenu>
#include <QPoint>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QSharedPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QWeakPointer>
#include <QStatusBar>
#include <QSystemTrayIcon>
#include <QToolButton>
#include <QTimer>
#include <QVBoxLayout>

namespace {
constexpr int PAGE_SIZE = 30;
}

MainWindow::MainWindow(QWidget *parent)
	: QMainWindow(parent), m_api(new ApiClient(this)), m_sync(new ClipboardSync(m_api, this)) {
	setWindowTitle(QStringLiteral("ZETAI剪切板"));
	setWindowIcon(QIcon(QStringLiteral(":/icon.png")));
	resize(960, 620);
	setupUi();
	setupTray();

	auto &settings = AppSettings::instance();
	m_api->setServer(settings.server());
	m_api->setToken(settings.token());
	refreshConfig();

	connect(m_api, &ApiClient::sessionExpired, this, &MainWindow::onSessionExpired);
	connect(m_sync, &ClipboardSync::statusChanged, this, [this](const QString &text) {
		statusBar()->showMessage(text, 5000);
	});
	connect(m_sync, &ClipboardSync::errorOccurred, this, [this](const QString &text) {
		statusBar()->showMessage(text, 8000);
		m_statusLabel->setText(text);
	});
	connect(m_sync, &ClipboardSync::itemReceived, this, [this](const ClipItem &) {
		loadDevices();
	});
	connect(m_sync, &ClipboardSync::itemUploaded, this, [this](const ClipItem &) {
		loadDevices();
	});

	// 登录状态心跳：每小时上报一次，服务端刷新最近登录时间并顺延会话有效期
	m_heartbeatTimer = new QTimer(this);
	m_heartbeatTimer->setInterval(60 * 60 * 1000);
	connect(m_heartbeatTimer, &QTimer::timeout, this, [this] {
		if (AppSettings::instance().isLoggedIn()) {
			m_api->heartbeat([this](const ApiClient::Result &result) {
				// 心跳成功后刷新设备列表，让「最近登录」时间同步更新（不打断当前历史浏览）
				if (result.ok) loadDevices(false);
			});
		}
	});

	if (settings.isLoggedIn()) {
		onLoggedIn();
	} else {
		QTimer::singleShot(0, this, &MainWindow::showLogin);
	}
}

void MainWindow::setupUi() {
	auto *central = new QWidget(this);
	setCentralWidget(central);
	auto *root = new QVBoxLayout(central);

	auto *bar = new QHBoxLayout();
	bar->setSpacing(8);
	m_statusLabel = new QLabel(QStringLiteral("未登录"), central);
	// 搜索框放在同步状态提示旁，全局跨设备搜索
	m_search = new QLineEdit(central);
	m_search->setPlaceholderText(QStringLiteral("搜索内容或设备名…"));
	m_search->setClearButtonEnabled(true);
	m_search->setMinimumWidth(220);
	m_search->setToolTip(QStringLiteral("跨设备全局搜索剪贴板内容或设备名"));
	m_refreshButton = new QPushButton(QStringLiteral("刷新"), central);
	m_refreshButton->setToolTip(QStringLiteral("立即同步并刷新列表"));
	m_pushButton = new QPushButton(QStringLiteral("推送剪贴板"), central);
	m_pushButton->setToolTip(QStringLiteral("把当前系统剪贴板内容推送到云端"));
	m_pushButton->setStyleSheet(QStringLiteral(
		"QPushButton{background:#2f6fed;color:#fff;border:none;border-radius:4px;padding:5px 14px;font-weight:bold;}"
		"QPushButton:hover{background:#2559c9;}"
		"QPushButton:pressed{background:#1e47a3;}"));
	// 次要操作收进「更多」菜单，避免顶部一行过于拥挤
	m_moreButtonTop = new QToolButton(central);
	m_moreButtonTop->setText(QStringLiteral("更多 ▾"));
	m_moreButtonTop->setToolButtonStyle(Qt::ToolButtonTextOnly);
	m_moreButtonTop->setPopupMode(QToolButton::InstantPopup);
	auto *moreMenu = new QMenu(m_moreButtonTop);
	auto *devicesAction = moreMenu->addAction(QStringLiteral("设备管理"));
	auto *settingsAction = moreMenu->addAction(QStringLiteral("设置"));
	moreMenu->addSeparator();
	auto *logoutAction = moreMenu->addAction(QStringLiteral("退出登录"));
	m_moreButtonTop->setMenu(moreMenu);
	bar->addWidget(m_statusLabel);
	bar->addWidget(m_search, 1);
	bar->addWidget(m_refreshButton);
	bar->addWidget(m_pushButton);
	bar->addWidget(m_moreButtonTop);
	root->addLayout(bar);

	// 主体：左栏设备列表 | 中栏历史记录 | 右栏详情，与网页端布局一致
	auto *splitter = new QSplitter(Qt::Horizontal, central);

	// 左栏：所有设备，第一项为「全部设备」
	auto *devicePane = new QWidget(splitter);
	auto *deviceLayout = new QVBoxLayout(devicePane);
	m_deviceCountLabel = new QLabel(QStringLiteral("共 0 台设备"), devicePane);
	m_deviceList = new QListWidget(devicePane);
	m_deviceList->setAlternatingRowColors(true);
	m_deviceList->setContextMenuPolicy(Qt::CustomContextMenu);
	m_deviceList->setToolTip(QStringLiteral("点击设备查看记录 · 右键移除设备"));
	deviceLayout->addWidget(m_deviceCountLabel);
	deviceLayout->addWidget(m_deviceList, 1);
	splitter->addWidget(devicePane);

	// 中栏：选中设备的历史记录
	auto *left = new QWidget(splitter);
	auto *leftLayout = new QVBoxLayout(left);
	m_list = new QListWidget(left);
	m_list->setAlternatingRowColors(true);
	leftLayout->addWidget(m_list, 1);
	auto *leftButtons = new QHBoxLayout();
	m_moreButton = new QPushButton(QStringLiteral("加载更多"), left);
	m_clearButton = new QPushButton(QStringLiteral("清空记录"), left);
	m_moreButton->setEnabled(false);
	leftButtons->addWidget(m_moreButton);
	leftButtons->addWidget(m_clearButton);
	leftLayout->addLayout(leftButtons);
	splitter->addWidget(left);

	// 右栏：当前选中记录的详情
	auto *right = new QWidget(splitter);
	auto *rightLayout = new QVBoxLayout(right);
	m_meta = new QLabel(QStringLiteral("请选择左侧记录"), right);
	m_meta->setWordWrap(true);
	m_detail = new QPlainTextEdit(right);
	m_detail->setReadOnly(true);
	m_detail->setLineWrapMode(QPlainTextEdit::WidgetWidth);
	auto *rightButtons = new QHBoxLayout();
	m_copyButton = new QPushButton(QStringLiteral("复制到本机"), right);
	m_exportButton = new QPushButton(QStringLiteral("导出"), right);
	m_deleteButton = new QPushButton(QStringLiteral("删除"), right);
	m_copyButton->setEnabled(false);
	m_exportButton->setEnabled(false);
	m_deleteButton->setEnabled(false);
	rightButtons->addWidget(m_copyButton);
	rightButtons->addWidget(m_exportButton);
	rightButtons->addStretch(1);
	rightButtons->addWidget(m_deleteButton);
	rightLayout->addWidget(m_meta);
	rightLayout->addWidget(m_detail, 1);
	rightLayout->addLayout(rightButtons);
	splitter->addWidget(right);

	splitter->setStretchFactor(0, 2);
	splitter->setStretchFactor(1, 4);
	splitter->setStretchFactor(2, 5);
	root->addWidget(splitter, 1);
	statusBar()->showMessage(QStringLiteral("就绪"));

	connect(m_deviceList, &QListWidget::currentRowChanged, this, [this](int) {
		// 搜索为全局模式，切换设备时清空搜索词回到按设备浏览
		if (m_search && !m_search->text().isEmpty()) {
			QSignalBlocker blocker(m_search);
			m_search->clear();
		}
		loadHistory(true);
	});
	connect(m_deviceList, &QListWidget::customContextMenuRequested, this,
			&MainWindow::showDeviceMenu);
	m_searchTimer = new QTimer(this);
	m_searchTimer->setSingleShot(true);
	m_searchTimer->setInterval(250);
	connect(m_searchTimer, &QTimer::timeout, this, [this] { loadHistory(true); });
	connect(m_search, &QLineEdit::textChanged, this, [this] {
		m_searchTimer->start();
	});
	connect(m_refreshButton, &QPushButton::clicked, this, [this] {
		m_sync->refreshNow();
		loadDevices();
	});
	connect(m_pushButton, &QPushButton::clicked, this,
			[this] { m_sync->pushText(QGuiApplication::clipboard()->text()); });
	connect(devicesAction, &QAction::triggered, this, &MainWindow::openDevices);
	connect(settingsAction, &QAction::triggered, this, &MainWindow::openSettings);
	connect(logoutAction, &QAction::triggered, this, &MainWindow::doLogout);
	connect(m_moreButton, &QPushButton::clicked, this, [this] { loadHistory(false); });
	connect(m_clearButton, &QPushButton::clicked, this, &MainWindow::clearVisible);
	connect(m_copyButton, &QPushButton::clicked, this, &MainWindow::copySelected);
	connect(m_exportButton, &QPushButton::clicked, this, &MainWindow::exportSelected);
	connect(m_deleteButton, &QPushButton::clicked, this, &MainWindow::deleteSelected);
	connect(m_list, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *, QListWidgetItem *) {
		const ClipItem item = selectedItem();
		const bool valid = item.id > 0;
		m_detail->setPlainText(valid ? item.content : QString());
		m_meta->setText(valid ? QStringLiteral("%1 · %2 · %3 字")
								   .arg(item.device.isEmpty() ? QStringLiteral("未知设备") : item.device,
										item.timeLabel(), QString::number(item.content.length()))
							 : QStringLiteral("请选择左侧记录"));
		m_copyButton->setEnabled(valid);
		m_exportButton->setEnabled(valid);
		m_deleteButton->setEnabled(valid);
	});
}

void MainWindow::setupTray() {
	if (!QSystemTrayIcon::isSystemTrayAvailable()) return;
	m_tray = new QSystemTrayIcon(QIcon(QStringLiteral(":/icon.png")), this);
	m_tray->setToolTip(QStringLiteral("ZETAI剪切板"));
	auto *menu = new QMenu(this);
	auto *showAction = menu->addAction(QStringLiteral("显示主窗口"));
	m_syncAction = menu->addAction(QStringLiteral("暂停自动同步"));
	auto *syncNowAction = menu->addAction(QStringLiteral("立即同步"));
	auto *pushAction = menu->addAction(QStringLiteral("推送当前剪贴板"));
	menu->addSeparator();
	auto *quitAction = menu->addAction(QStringLiteral("退出"));
	m_tray->setContextMenu(menu);

	connect(showAction, &QAction::triggered, this, [this] {
		showNormal();
		raise();
		activateWindow();
	});
	connect(m_syncAction, &QAction::triggered, this, [this] { setSyncEnabled(!m_sync->isRunning()); });
	connect(syncNowAction, &QAction::triggered, this, [this] {
		m_sync->refreshNow();
		loadHistory(true);
	});
	connect(pushAction, &QAction::triggered, this,
			[this] { m_sync->pushText(QGuiApplication::clipboard()->text()); });
	connect(quitAction, &QAction::triggered, this, [this] {
		m_quitting = true;
		qApp->quit();
	});
	connect(m_tray, &QSystemTrayIcon::activated, this,
			[this](QSystemTrayIcon::ActivationReason reason) {
				if (reason != QSystemTrayIcon::Trigger && reason != QSystemTrayIcon::DoubleClick) return;
				if (isVisible()) hide();
				else { showNormal(); raise(); activateWindow(); }
			});
	m_tray->show();
	updateSyncAction();
}

void MainWindow::updateSyncAction() {
	if (m_syncAction) {
		m_syncAction->setText(m_sync->isRunning() ? QStringLiteral("暂停自动同步")
												  : QStringLiteral("开启自动同步"));
	}
}

void MainWindow::setSyncEnabled(bool enabled) {
	if (enabled) m_sync->start();
	else m_sync->stop();
	updateSyncAction();
	m_statusLabel->setText(enabled ? QStringLiteral("自动同步已开启") : QStringLiteral("自动同步已暂停"));
}

void MainWindow::showLogin() {
	LoginDialog dialog(m_api, this);
	if (dialog.exec() != QDialog::Accepted) {
		m_quitting = true;
		qApp->quit();
		return;
	}
	onLoggedIn();
}

void MainWindow::refreshConfig() {
	// /api/config 是公开接口；把服务端单条长度上限同步到本地供上传校验使用
	m_api->getConfig([](const ApiClient::Result &result) {
		if (!result.ok) return;
		const int maxLength = result.data.value(QStringLiteral("max_content_length")).toInt();
		if (maxLength > 0) AppSettings::instance().setMaxContentLength(maxLength);
	});
}

void MainWindow::onLoggedIn() {
	auto &settings = AppSettings::instance();
	m_api->setServer(settings.server());
	m_api->setToken(settings.token());
	refreshConfig();
	startHeartbeat();
	m_statusLabel->setText(QStringLiteral("%1 @ %2")
							   .arg(settings.username(), settings.server()));
	setSyncEnabled(true);
	loadDevices();
}

void MainWindow::startHeartbeat() {
	if (!m_heartbeatTimer) return;
	// 进入主界面立即上报一次，之后每小时一次
	if (AppSettings::instance().isLoggedIn()) {
		m_api->heartbeat([](const ApiClient::Result &) {});
	}
	m_heartbeatTimer->start();
}

void MainWindow::onSessionExpired() {
	if (m_heartbeatTimer) m_heartbeatTimer->stop();
	m_sync->stop();
	updateSyncAction();
	AppSettings::instance().clearSession();
	m_api->setToken(QString());
	m_statusLabel->setText(QStringLiteral("登录已过期"));
	QMessageBox::information(this, QStringLiteral("登录已过期"),
							 QStringLiteral("登录已过期，请重新登录"));
	showLogin();
}

void MainWindow::loadDevices(bool reloadHistory) {
	m_api->getDevices([this, reloadHistory](const ApiClient::Result &result) {
		if (!result.ok) return;
		const QString previous = deviceFilter();
		m_currentSessionId = result.data.value(QStringLiteral("current_session_id")).toString();
		QSignalBlocker blocker(m_deviceList);
		m_deviceList->clear();
		auto *allItem = new QListWidgetItem(QStringLiteral("全部设备"));
		allItem->setData(Qt::UserRole, QString());
		allItem->setToolTip(QStringLiteral("全部设备"));
		m_deviceList->addItem(allItem);

		const auto devices = result.data.value(QStringLiteral("devices")).toArray();
		m_deviceCountLabel->setText(QStringLiteral("共 %1 台设备").arg(devices.size()));
		int selectIndex = 0;
		for (const auto &value : devices) {
			const QJsonObject obj = value.toObject();
			QString name = obj.value(QStringLiteral("device")).toString();
			if (name.isEmpty()) name = QStringLiteral("未命名设备");
			const bool current = obj.value(QStringLiteral("current")).toBool();
			const QString client = obj.value(QStringLiteral("client")).toString();
			const QString clientLabel = client == QStringLiteral("app")
											? QStringLiteral("手机 App")
											: client == QStringLiteral("desktop")
												? QStringLiteral("Windows 桌面端")
												: QStringLiteral("网页端");
			QString meta = clientLabel;
			if (current) meta += QStringLiteral(" · 本机");
			const QString loginAt = obj.value(QStringLiteral("last_login_at")).toString();
			if (!loginAt.isEmpty()) {
				const QDateTime dt = QDateTime::fromString(loginAt, Qt::ISODateWithMs);
				meta += QStringLiteral(" · 最近登录 ") +
						(dt.isValid() ? dt.toString(QStringLiteral("MM-dd HH:mm")) : loginAt);
			}

			QStringList sessionIds;
			const auto sessionArray = obj.value(QStringLiteral("session_ids")).toArray();
			for (const auto &sid : sessionArray) {
				const QString id = sid.toString();
				if (!id.isEmpty() && id != m_currentSessionId) sessionIds.append(id);
			}

			auto *item = new QListWidgetItem(QStringLiteral("%1\n%2").arg(name, meta));
			item->setData(Qt::UserRole, name);
			item->setData(Qt::UserRole + 1, sessionIds);
			item->setToolTip(name + QStringLiteral("\n") + meta);
			m_deviceList->addItem(item);
			if (current && previous.isEmpty()) selectIndex = m_deviceList->count() - 1;
			if (!previous.isEmpty() && name == previous) selectIndex = m_deviceList->count() - 1;
		}
		if (m_deviceList->count() > 0) m_deviceList->setCurrentRow(selectIndex);
		// 列表重建期间屏蔽了信号，这里主动按当前选中设备刷新历史
		if (reloadHistory) loadHistory(true);
	});
}

void MainWindow::showDeviceMenu(const QPoint &pos) {
	QListWidgetItem *item = m_deviceList->itemAt(pos);
	if (!item) return;
	const QString deviceName = item->data(Qt::UserRole).toString();
	if (deviceName.isEmpty()) return; // 「全部设备」不提供移除

	const QStringList sessionIds = item->data(Qt::UserRole + 1).toStringList();
	QMenu menu(m_deviceList);
	QAction *title = menu.addAction(deviceName);
	title->setEnabled(false);
	menu.addSeparator();
	QAction *removeAction = menu.addAction(QStringLiteral("移除设备"));
	removeAction->setEnabled(!sessionIds.isEmpty());
	if (sessionIds.isEmpty()) {
		removeAction->setToolTip(QStringLiteral("当前设备请通过「更多 → 退出登录」下线"));
	}
	QAction *note = menu.addAction(QStringLiteral("移除后该设备立即退出登录，剪贴板记录一并删除"));
	note->setEnabled(false);

	QAction *chosen = menu.exec(m_deviceList->viewport()->mapToGlobal(pos));
	if (chosen == removeAction && !sessionIds.isEmpty()) {
		removeDeviceSessions(deviceName, sessionIds);
	}
}

void MainWindow::removeDeviceSessions(const QString &deviceName, const QStringList &sessionIds) {
	const QString tip = QStringLiteral("确定移除设备「%1」吗？\n该设备的登录状态会立即失效，剪贴板记录会一并删除（同名设备仍有其他登录时保留）。")
							.arg(deviceName);
	if (QMessageBox::question(this, QStringLiteral("移除设备"), tip) != QMessageBox::Yes) return;

	// 串行撤销该设备名下全部非当前会话；QSharedPointer 保活上下文，QPointer 防止窗口已销毁
	struct RemoveState {
		QStringList ids;
		int index = 0;
		int deleted = 0;
		int clipsDeleted = 0;
		bool failed = false;
		QString error;
		std::function<void()> step;
	};
	auto state = QSharedPointer<RemoveState>::create();
	state->ids = sessionIds;
	QPointer<MainWindow> guard(this);
	QWeakPointer<RemoveState> weakState = state;
	state->step = [this, guard, weakState]() {
		auto state = weakState.toStrongRef();
		if (!guard || !state) return;
		if (state->index >= state->ids.size()) {
			if (state->failed) {
				statusBar()->showMessage(QStringLiteral("移除失败：") + state->error, 8000);
			} else {
				statusBar()->showMessage(QStringLiteral("已移除设备；删除会话 %1 个，剪贴板记录 %2 条")
											 .arg(state->deleted)
											 .arg(state->clipsDeleted),
										 6000);
			}
			loadDevices();
			return;
		}
		const QString id = state->ids.at(state->index++);
		m_api->revokeSession(id, [guard, state](const ApiClient::Result &result) {
			if (!guard) return;
			if (!result.ok) {
				state->failed = true;
				state->error = result.error;
			} else {
				state->deleted += result.data.value(QStringLiteral("deleted")).toInt();
				state->clipsDeleted += result.data.value(QStringLiteral("clipboard_deleted")).toInt();
			}
			state->step();
		});
	};
	state->step();
}

QString MainWindow::deviceFilter() const {
	if (!m_deviceList || m_deviceList->currentRow() <= 0) return QString();
	QListWidgetItem *item = m_deviceList->currentItem();
	return item ? item->data(Qt::UserRole).toString() : QString();
}

void MainWindow::refreshList() {
	m_list->clear();
	const QString keyword = m_search ? m_search->text().trimmed() : QString();
	int shown = 0;
	for (const auto &item : m_items) {
		if (!keyword.isEmpty() &&
			!item.content.contains(keyword, Qt::CaseInsensitive) &&
			!item.device.contains(keyword, Qt::CaseInsensitive))
			continue;
		addListItem(item);
		++shown;
	}
	m_statusLabel->setText(QStringLiteral("%1 · 每 %2 秒同步一次")
							   .arg(keyword.isEmpty()
										? QStringLiteral("共 %1 条记录").arg(m_items.size())
										: QStringLiteral("搜索「%1」· 匹配 %2 条记录").arg(keyword, QString::number(shown)),
									QString::number(AppSettings::instance().pollSeconds())));
}

void MainWindow::addListItem(const ClipItem &item) {
	auto *row = new QListWidgetItem(m_list);
	row->setText(QStringLiteral("%1\n%2 · %3 · %4 字")
					 .arg(item.preview(),
						  item.device.isEmpty() ? QStringLiteral("未知设备") : item.device,
						  item.timeLabel(), QString::number(item.content.length())));
	row->setData(Qt::UserRole, QVariant(static_cast<qlonglong>(item.id)));
	m_list->addItem(row);
}

void MainWindow::loadHistory(bool reset) {
	const int requestId = ++m_historyRequestId;
	const qint64 before = reset ? 0 : m_before;
	const QString keyword = m_search ? m_search->text().trimmed() : QString();
	// 搜索为全局模式：跨所有设备按关键词检索，忽略当前设备筛选
	const QString device = keyword.isEmpty() ? deviceFilter() : QString();
	m_api->getHistory(PAGE_SIZE, before, device, keyword,
					  [this, reset, requestId](const ApiClient::Result &result) {
		if (requestId != m_historyRequestId) return; // 丢弃过期响应
		if (!result.ok) {
			statusBar()->showMessage(QStringLiteral("加载失败：") + result.error, 8000);
			return;
		}
		if (reset) {
			m_items.clear();
			m_list->clear();
			m_before = 0;
		}
		const auto items = result.data.value(QStringLiteral("items")).toArray();
		for (const auto &value : items) {
			const ClipItem item = ClipItem::fromJson(value.toObject());
			if (item.id <= 0) continue;
			m_items.push_back(item);
			m_before = item.id;
		}
		m_hasMore = result.data.value(QStringLiteral("hasMore")).toBool();
		m_moreButton->setEnabled(m_hasMore);
		refreshList();
	});
}

ClipItem MainWindow::selectedItem() const {
	auto *row = m_list->currentItem();
	if (!row) return {};
	const qint64 id = row->data(Qt::UserRole).toLongLong();
	for (const auto &item : m_items) {
		if (item.id == id) return item;
	}
	return {};
}

void MainWindow::copySelected() {
	const ClipItem item = selectedItem();
	if (item.id <= 0) return;
	m_sync->applyToLocalClipboard(item.content);
	statusBar()->showMessage(QStringLiteral("已复制到本机剪贴板"), 5000);
}

void MainWindow::exportSelected() {
	const ClipItem item = selectedItem();
	if (item.id <= 0) return;
	const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("导出记录"),
													  QStringLiteral("clip-%1.txt").arg(item.id),
													  QStringLiteral("文本文件 (*.txt);;所有文件 (*)"));
	if (path.isEmpty()) return;
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		QMessageBox::warning(this, QStringLiteral("导出失败"), file.errorString());
		return;
	}
	file.write(item.content.toUtf8());
	file.close();
	statusBar()->showMessage(QStringLiteral("已导出到 ") + path, 5000);
}

void MainWindow::deleteSelected() {
	const ClipItem item = selectedItem();
	if (item.id <= 0) return;
	if (QMessageBox::question(this, QStringLiteral("删除记录"),
							  QStringLiteral("确定删除这条剪贴板记录吗？")) != QMessageBox::Yes)
		return;
	m_api->deleteClip(item.id, QString(), [this](const ApiClient::Result &result) {
		if (!result.ok) {
			statusBar()->showMessage(QStringLiteral("删除失败：") + result.error, 8000);
			return;
		}
		loadHistory(true);
	});
}

void MainWindow::clearVisible() {
	const QString device = deviceFilter();
	const QString tip = device.isEmpty()
							? QStringLiteral("确定清空当前账号的全部剪贴板记录吗？此操作不可恢复。")
							: QStringLiteral("确定清空设备「%1」的全部剪贴板记录吗？此操作不可恢复。").arg(device);
	if (QMessageBox::question(this, QStringLiteral("清空记录"), tip) != QMessageBox::Yes) return;
	m_api->deleteClip(0, device, [this](const ApiClient::Result &result) {
		if (!result.ok) {
			statusBar()->showMessage(QStringLiteral("清空失败：") + result.error, 8000);
			return;
		}
		AppSettings::instance().resetLastSeenId();
		loadHistory(true);
	});
}

void MainWindow::openDevices() {
	DeviceDialog dialog(m_api, this);
	connect(&dialog, &DeviceDialog::devicesChanged, this, [this] { loadDevices(); });
	dialog.exec();
}

void MainWindow::openSettings() {
	SettingsDialog dialog(m_api, this);
	connect(&dialog, &SettingsDialog::settingsChanged, this, [this] { m_sync->reloadSettings(); });
	if (dialog.exec() != QDialog::Accepted) return;
	if (dialog.serverChanged()) {
		if (m_heartbeatTimer) m_heartbeatTimer->stop();
		m_sync->stop();
		updateSyncAction();
		AppSettings::instance().clearSession();
		m_api->setToken(QString());
		showLogin();
	} else {
		loadHistory(true);
	}
}

void MainWindow::doLogout() {
	m_api->logout([this](const ApiClient::Result &) {
		if (m_heartbeatTimer) m_heartbeatTimer->stop();
		m_sync->stop();
		updateSyncAction();
		AppSettings::instance().clearSession();
		m_api->setToken(QString());
		m_statusLabel->setText(QStringLiteral("未登录"));
		m_list->clear();
		m_items.clear();
		m_detail->clear();
		showLogin();
	});
}

void MainWindow::closeEvent(QCloseEvent *event) {
	if (!m_quitting && m_tray && AppSettings::instance().minimizeToTray()) {
		hide();
		event->ignore();
		if (m_tray->isVisible()) {
			m_tray->showMessage(QStringLiteral("ZETAI剪切板"),
								QStringLiteral("已最小化到托盘，自动同步仍在运行"),
								QSystemTrayIcon::Information, 3000);
		}
		return;
	}
	m_quitting = true;
	QMainWindow::closeEvent(event);
	qApp->quit();
}
