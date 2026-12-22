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
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QStatusBar>
#include <QSystemTrayIcon>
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
		loadHistory(true);
		loadDevices();
	});
	connect(m_sync, &ClipboardSync::itemUploaded, this, [this](const ClipItem &) {
		loadHistory(true);
		loadDevices();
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
	m_statusLabel = new QLabel(QStringLiteral("未登录"), central);
	m_deviceCombo = new QComboBox(central);
	m_deviceCombo->addItem(QStringLiteral("全部设备"));
	// 设备名可能较长（如「Windows · 主机名（本机）」），给下拉框足够宽度避免被截断
	m_deviceCombo->setMinimumWidth(280);
	m_refreshButton = new QPushButton(QStringLiteral("刷新"), central);
	m_pushButton = new QPushButton(QStringLiteral("推送当前剪贴板"), central);
	m_manageDevicesButton = new QPushButton(QStringLiteral("设备管理"), central);
	m_settingsButton = new QPushButton(QStringLiteral("设置"), central);
	m_logoutButton = new QPushButton(QStringLiteral("退出登录"), central);
	bar->addWidget(m_statusLabel, 1);
	bar->addWidget(m_deviceCombo);
	bar->addWidget(m_refreshButton);
	bar->addWidget(m_pushButton);
	bar->addWidget(m_manageDevicesButton);
	bar->addWidget(m_settingsButton);
	bar->addWidget(m_logoutButton);
	root->addLayout(bar);

	auto *splitter = new QSplitter(Qt::Horizontal, central);
	auto *left = new QWidget(splitter);
	auto *leftLayout = new QVBoxLayout(left);
	m_search = new QLineEdit(left);
	m_search->setPlaceholderText(QStringLiteral("搜索内容或设备名…"));
	m_search->setClearButtonEnabled(true);
	m_list = new QListWidget(left);
	m_list->setAlternatingRowColors(true);
	leftLayout->addWidget(m_search);
	leftLayout->addWidget(m_list, 1);
	auto *leftButtons = new QHBoxLayout();
	m_moreButton = new QPushButton(QStringLiteral("加载更多"), left);
	m_clearButton = new QPushButton(QStringLiteral("清空记录"), left);
	m_moreButton->setEnabled(false);
	leftButtons->addWidget(m_moreButton);
	leftButtons->addWidget(m_clearButton);
	leftLayout->addLayout(leftButtons);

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

	splitter->addWidget(left);
	splitter->addWidget(right);
	splitter->setStretchFactor(0, 3);
	splitter->setStretchFactor(1, 5);
	root->addWidget(splitter, 1);
	statusBar()->showMessage(QStringLiteral("就绪"));

	connect(m_deviceCombo, &QComboBox::currentIndexChanged, this,
			[this](int) { loadHistory(true); });
	connect(m_deviceCombo, &QComboBox::currentTextChanged, this,
			[this](const QString &text) { m_deviceCombo->setToolTip(text); });
	connect(m_search, &QLineEdit::textChanged, this, [this] { refreshList(); });
	connect(m_refreshButton, &QPushButton::clicked, this, [this] {
		m_sync->refreshNow();
		loadHistory(true);
		loadDevices();
	});
	connect(m_pushButton, &QPushButton::clicked, this,
			[this] { m_sync->pushText(QGuiApplication::clipboard()->text()); });
	connect(m_manageDevicesButton, &QPushButton::clicked, this, &MainWindow::openDevices);
	connect(m_settingsButton, &QPushButton::clicked, this, &MainWindow::openSettings);
	connect(m_logoutButton, &QPushButton::clicked, this, &MainWindow::doLogout);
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
	m_statusLabel->setText(QStringLiteral("%1 @ %2")
							   .arg(settings.username(), settings.server()));
	setSyncEnabled(true);
	loadDevices();
	loadHistory(true);
}

void MainWindow::onSessionExpired() {
	m_sync->stop();
	updateSyncAction();
	AppSettings::instance().clearSession();
	m_api->setToken(QString());
	m_statusLabel->setText(QStringLiteral("登录已过期"));
	QMessageBox::information(this, QStringLiteral("登录已过期"),
							 QStringLiteral("登录已过期，请重新登录"));
	showLogin();
}

void MainWindow::loadDevices() {
	m_api->getDevices([this](const ApiClient::Result &result) {
		if (!result.ok) return;
		const QString previous = m_deviceCombo->currentText();
		const int count = m_deviceCombo->count();
		for (int i = 1; i < count; ++i) m_deviceCombo->removeItem(1);
		const auto devices = result.data.value(QStringLiteral("devices")).toArray();
		for (const auto &value : devices) {
			const QJsonObject obj = value.toObject();
			QString name = obj.value(QStringLiteral("device")).toString();
			if (name.isEmpty()) name = QStringLiteral("未命名设备");
			if (obj.value(QStringLiteral("current")).toBool()) name += QStringLiteral("（本机）");
			m_deviceCombo->addItem(name);
		}
		if (!previous.isEmpty()) {
			const int index = m_deviceCombo->findText(previous);
			if (index > 0) m_deviceCombo->setCurrentIndex(index);
		}
	});
}

QString MainWindow::deviceFilter() const {
	if (m_deviceCombo->currentIndex() <= 0) return QString();
	QString name = m_deviceCombo->currentText();
	name.remove(QStringLiteral("（本机）"));
	return name;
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
										: QStringLiteral("匹配 %1 / %2 条记录").arg(shown).arg(m_items.size()),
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
	if (m_loading) return;
	m_loading = true;
	const qint64 before = reset ? 0 : m_before;
	m_api->getHistory(PAGE_SIZE, before, deviceFilter(), [this, reset](const ApiClient::Result &result) {
		m_loading = false;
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
	connect(&dialog, &DeviceDialog::devicesChanged, this, [this] {
		loadDevices();
		loadHistory(true);
	});
	dialog.exec();
}

void MainWindow::openSettings() {
	SettingsDialog dialog(m_api, this);
	connect(&dialog, &SettingsDialog::settingsChanged, this, [this] { m_sync->reloadSettings(); });
	if (dialog.exec() != QDialog::Accepted) return;
	if (dialog.serverChanged()) {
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
