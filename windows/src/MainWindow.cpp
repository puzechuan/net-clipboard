#include "MainWindow.h"

#include "AccountDialog.h"
#include "ApiClient.h"
#include "AppDialog.h"
#include "AppSettings.h"
#include "ClipboardSync.h"
#include "DeviceDialog.h"
#include "LoginDialog.h"
#include "SettingsDialog.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QDateTime>
#include <QFile>
#include <QFileDialog>
#include <QFont>
#include <QFontMetrics>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QItemSelectionModel>
#include <QJsonArray>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMenu>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSharedPointer>
#include <QStyle>
#include <QStyleOptionToolButton>
#include <QStyledItemDelegate>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWeakPointer>

#include <functional>

// 点击后图标平滑旋转一圈的工具按钮
class SpinToolButton : public QToolButton {
public:
	explicit SpinToolButton(QWidget *parent = nullptr) : QToolButton(parent) {
		m_timer = new QTimer(this);
		m_timer->setInterval(20);
		connect(m_timer, &QTimer::timeout, this, [this] {
			m_angle += 18.0;
			if (m_angle >= 360.0) {
				m_angle = 0.0;
				m_timer->stop();
			}
			update();
		});
	}

	void spin() {
		if (m_timer->isActive()) return;
		m_angle = 0.0;
		m_timer->start();
	}

protected:
	void paintEvent(QPaintEvent *) override {
		QStyleOptionToolButton opt;
		initStyleOption(&opt);
		const QString glyph = opt.text;
		opt.text.clear();
		opt.icon = QIcon();
		QPainter painter(this);
		style()->drawComplexControl(QStyle::CC_ToolButton, &opt, &painter, this);
		if (!glyph.isEmpty()) {
			painter.save();
			painter.setRenderHint(QPainter::Antialiasing, true);
			painter.translate(rect().center());
			painter.rotate(m_angle);
			painter.setFont(font());
			painter.setPen(palette().color(QPalette::ButtonText));
			painter.drawText(QRect(-rect().width() / 2, -rect().height() / 2,
								   rect().width(), rect().height()),
							 Qt::AlignCenter, glyph);
			painter.restore();
		}
	}

private:
	QTimer *m_timer = nullptr;
	qreal m_angle = 0.0;
};

namespace {
constexpr int PAGE_SIZE = 30;

QString formatCreatedAt(const QString &createdAt) {
	QDateTime dt = QDateTime::fromString(createdAt, Qt::ISODateWithMs);
	if (!dt.isValid()) dt = QDateTime::fromString(createdAt, Qt::ISODate);
	if (!dt.isValid()) return createdAt;
	return dt.toLocalTime().toString(QStringLiteral("yyyy/MM/dd HH:mm:ss"));
}

QString relativeLogin(const QString &loginAt) {
	const QDateTime dt = QDateTime::fromString(loginAt, Qt::ISODateWithMs);
	if (!dt.isValid()) return loginAt;
	const qint64 diff = QDateTime::currentDateTime().toMSecsSinceEpoch() - dt.toMSecsSinceEpoch();
	if (diff < 0) return QStringLiteral("刚刚");
	if (diff < 60 * 1000) return QStringLiteral("刚刚");
	if (diff < 60 * 60 * 1000) return QStringLiteral("%1 分钟前").arg(diff / (60 * 1000));
	if (diff < 24 * 60 * 60 * 1000) return QStringLiteral("%1 小时前").arg(diff / (60 * 60 * 1000));
	return QStringLiteral("%1 天前").arg(diff / (24 * 60 * 60 * 1000));
}

QString clientLabelOf(const QString &client) {
	if (client == QStringLiteral("app")) return QStringLiteral("手机 App");
	if (client == QStringLiteral("desktop")) return QStringLiteral("Windows 桌面端");
	return QStringLiteral("网页端");
}

QString limitPreview(const QString &text) {
	if (text.length() <= 600) return text;
	return text.left(600) + QStringLiteral("…");
}

// 设备列表项：选中黑底白字圆角胶囊，未选中白底灰字，与网页端一致
class DeviceDelegate : public QStyledItemDelegate {
public:
	explicit DeviceDelegate(QObject *parent = nullptr) : QStyledItemDelegate(parent) {}

	void paint(QPainter *painter, const QStyleOptionViewItem &option,
			   const QModelIndex &index) const override {
		const bool selected = option.state & QStyle::State_Selected;
		const bool hovered = (option.state & QStyle::State_MouseOver) && !selected;
		QRect rect = option.rect.adjusted(6, 1, -6, -1);

		if (selected || hovered) {
			painter->save();
			painter->setRenderHint(QPainter::Antialiasing, true);
			painter->setPen(Qt::NoPen);
			painter->setBrush(QColor(selected ? QStringLiteral("#111111") : QStringLiteral("#f5f5f5")));
			painter->drawRoundedRect(rect, 10, 10);
			painter->restore();
		}

		QFont nameFont = option.font;
		nameFont.setPixelSize(13);
		nameFont.setBold(true);
		QFont metaFont = option.font;
		metaFont.setPixelSize(11);

		const QString name = index.data(Qt::DisplayRole).toString();
		const QString meta = index.data(Qt::UserRole + 2).toString();
		const QFontMetrics nameFm(nameFont);
		const QFontMetrics metaFm(metaFont);
		const int textX = rect.left() + 12;
		const int textWidth = rect.width() - 24;

		painter->save();
		painter->setPen(QColor(selected ? QStringLiteral("#ffffff") : QStringLiteral("#0b0b0b")));
		painter->setFont(nameFont);
		painter->drawText(textX, rect.top() + 10, textWidth, 19, Qt::AlignVCenter,
						  nameFm.elidedText(name, Qt::ElideRight, textWidth));
		painter->setPen(QColor(selected ? QStringLiteral("#b8b8b8") : QStringLiteral("#757575")));
		painter->setFont(metaFont);
		painter->drawText(textX, rect.top() + 30, textWidth, 16, Qt::AlignVCenter,
						  metaFm.elidedText(meta, Qt::ElideRight, textWidth));
		painter->restore();
	}

	QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override {
		return QSize(220, 56);
	}
};

// 单条剪贴板记录卡片：时间/字数 + 内容 + 复制/导出/删除
class HistoryCard : public QFrame {
public:
	HistoryCard(const ClipItem &item,
				const std::function<void(qint64)> &onCopy,
				const std::function<void(qint64)> &onExport,
				const std::function<void(qint64)> &onDelete,
				QWidget *parent = nullptr)
		: QFrame(parent), m_id(item.id) {
		setObjectName(QStringLiteral("histCard"));
		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(14, 12, 14, 10);
		layout->setSpacing(6);

		auto *meta = new QLabel(QStringLiteral("%1 · %2 字")
									.arg(formatCreatedAt(item.createdAt), QString::number(item.content.length())),
								this);
		meta->setObjectName(QStringLiteral("cardMeta"));
		auto *content = new QLabel(limitPreview(item.content), this);
		content->setObjectName(QStringLiteral("cardContent"));
		content->setWordWrap(true);
		content->setTextInteractionFlags(Qt::TextSelectableByMouse);

		auto *actions = new QHBoxLayout();
		actions->setContentsMargins(0, 4, 0, 0);
		actions->setSpacing(2);
		auto *copy = new QPushButton(QStringLiteral("复制"), this);
		auto *exportBtn = new QPushButton(QStringLiteral("导出"), this);
		auto *del = new QPushButton(QStringLiteral("删除"), this);
		copy->setObjectName(QStringLiteral("cardAction"));
		exportBtn->setObjectName(QStringLiteral("cardAction"));
		del->setObjectName(QStringLiteral("cardDanger"));
		actions->addWidget(copy);
		actions->addWidget(exportBtn);
		actions->addWidget(del);
		actions->addStretch(1);

		layout->addWidget(meta);
		layout->addWidget(content);
		layout->addLayout(actions);

		connect(copy, &QPushButton::clicked, this, [this, onCopy] { onCopy(m_id); });
		connect(exportBtn, &QPushButton::clicked, this, [this, onExport] { onExport(m_id); });
		connect(del, &QPushButton::clicked, this, [this, onDelete] { onDelete(m_id); });
	}

private:
	qint64 m_id = 0;
};

constexpr char kStyleSheet[] = R"(
#rootWidget { background: #f6f6f6; }
#topBar { background: #ffffff; border: 1px solid #e6e6e6; border-radius: 14px; }
#topSearch { border: 1px solid #e3e3e3; border-radius: 12px; padding: 6px 12px; font-size: 12px; background: #fafafa; color: #0b0b0b; }
#topSearch:focus { border-color: #bdbdbd; background: #ffffff; }
#topToolBtn { background: transparent; border: none; border-radius: 8px; color: #0b0b0b; font-size: 12px; font-weight: 600; padding: 6px 12px; }
#topToolBtn:hover { background: #f3f3f3; }
#topUserBtn { background: #f5f5f5; border: 1px solid #e8e8e8; border-radius: 14px; color: #0b0b0b; font-size: 12px; font-weight: 600; padding: 5px 14px; }
#topUserBtn:hover { background: #ededed; }
#topSep { background: #ededed; }
#pane { background: #ffffff; border: 1px solid #e6e6e6; border-radius: 18px; }
#paneHead, #histHead { border-bottom: 1px solid #ededed; }
#browseFoot, #composeFoot { border-top: 1px solid #ededed; }
#deviceList, #cardsScroll, #cardsHost, #composeWidget { background: transparent; border: none; }
#deviceList::item { border: none; }
#deviceCountLabel { font-size: 13px; font-weight: 600; color: #0b0b0b; }
#iconBtn { background: transparent; border: none; border-radius: 8px; color: #0b0b0b; font-size: 16px; padding: 4px 8px; }
#iconBtn:hover { background: #f5f5f5; }
#iconBtn::menu-button { width: 0; }
#hintText { font-size: 11px; color: #757575; }
#histTitle { font-size: 17px; font-weight: 700; color: #0b0b0b; }
#histMeta { font-size: 12px; color: #757575; }
#pillPrimary { background: #111111; color: #ffffff; border: none; border-radius: 15px; padding: 7px 15px; font-size: 13px; font-weight: 600; }
#pillPrimary:hover:enabled { background: #000000; }
#pillPrimary:disabled { background: #d9d9d9; color: #ffffff; }
#pillGhost { background: #ffffff; color: #0b0b0b; border: 1px solid #e3e3e3; border-radius: 15px; padding: 6px 13px; font-size: 13px; font-weight: 600; }
#pillGhost:hover:enabled { background: #f6f6f6; }
#pillGhost:disabled { color: #b5b5b5; }
#histCard { background: #fafafa; border: 1px solid #e8e8e8; border-radius: 12px; }
#cardMeta { font-size: 11px; color: #757575; }
#cardContent { font-size: 13px; color: #0b0b0b; }
#cardAction { background: transparent; border: none; color: #0b0b0b; font-size: 12px; padding: 4px 7px; }
#cardAction:hover { background: #f0f0f0; border-radius: 6px; }
#cardDanger { background: transparent; border: none; color: #dd3333; font-size: 12px; padding: 4px 7px; }
#cardDanger:hover { background: #fdeeee; border-radius: 6px; }
#loadMoreBtn { background: transparent; border: 1px dashed #d5d5d5; border-radius: 10px; color: #757575; font-size: 12px; padding: 8px; }
#loadMoreBtn:hover { color: #0b0b0b; border-color: #111111; }
#clearBtn, #textBtn { background: transparent; border: none; font-size: 12px; font-weight: 600; padding: 5px 8px; border-radius: 6px; }
#clearBtn { color: #dd3333; }
#textBtn { color: #0b0b0b; }
#clearBtn:hover, #textBtn:hover { background: #f5f5f5; }
#composeEdit { background: transparent; border: none; font-size: 14px; color: #0b0b0b; }
#composeCount { font-size: 11px; color: #757575; }
)";

}  // namespace

MainWindow::MainWindow(QWidget *parent)
	: QMainWindow(parent), m_api(new ApiClient(this)), m_sync(new ClipboardSync(m_api, this)) {
	setWindowTitle(QStringLiteral("ZETAI剪切板"));
	setWindowIcon(QIcon(QStringLiteral(":/icon.png")));
	resize(1080, 700);
	setMinimumSize(820, 560);
	setupUi();
	setupTray();

	auto &settings = AppSettings::instance();
	m_api->setServer(settings.server());
	m_api->setToken(settings.token());
	refreshConfig();

	connect(m_api, &ApiClient::sessionExpired, this, &MainWindow::onSessionExpired);
	connect(m_sync, &ClipboardSync::statusChanged, this, [this](const QString &text) {
		showStatus(text);
	});
	connect(m_sync, &ClipboardSync::errorOccurred, this, [this](const QString &text) {
		showStatus(text);
	});
	auto refreshAfterChange = [this] {
		loadDevices(false);
		loadHistory(true);
	};
	connect(m_sync, &ClipboardSync::itemReceived, this, refreshAfterChange);
	connect(m_sync, &ClipboardSync::itemUploaded, this, refreshAfterChange);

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

void MainWindow::bringToFront() {
	if (isMinimized()) showNormal();
	else show();
	raise();
	activateWindow();
	// 若正停留在登录/设置等模态对话框，一并置前
	if (QWidget *modal = QApplication::activeModalWidget()) {
		modal->raise();
		modal->activateWindow();
	}
}

void MainWindow::setupUi() {
	auto *central = new QWidget(this);
	central->setObjectName(QStringLiteral("rootWidget"));
	setCentralWidget(central);
	setStyleSheet(QString::fromUtf8(kStyleSheet));

	auto *outer = new QVBoxLayout(central);
	outer->setContentsMargins(14, 12, 14, 14);
	outer->setSpacing(12);

	// 顶部选项工具栏：搜索框 + 直接可见的选项按钮，不使用下拉菜单
	auto *topBar = new QWidget(central);
	topBar->setObjectName(QStringLiteral("topBar"));
	auto *topLayout = new QHBoxLayout(topBar);
	topLayout->setContentsMargins(12, 8, 12, 8);
	topLayout->setSpacing(6);
	m_search = new QLineEdit(topBar);
	m_search->setObjectName(QStringLiteral("topSearch"));
	m_search->setPlaceholderText(QStringLiteral("搜索内容或设备名…"));
	m_search->setClearButtonEnabled(true);
	m_search->setToolTip(QStringLiteral("跨设备全局搜索剪贴板内容或设备名"));
	m_search->setFixedWidth(340);
	topLayout->addWidget(m_search);
	topLayout->addStretch(1);

	auto *devicesBtn = new QPushButton(QStringLiteral("设备管理"), topBar);
	auto *settingsBtn = new QPushButton(QStringLiteral("设置"), topBar);
	m_userButton = new QPushButton(topBar);
	m_userButton->setObjectName(QStringLiteral("topUserBtn"));
	m_userButton->setToolTip(QStringLiteral("账号：修改密码 / 绑定邮箱 / 退出登录"));
	devicesBtn->setObjectName(QStringLiteral("topToolBtn"));
	settingsBtn->setObjectName(QStringLiteral("topToolBtn"));
	auto *sep = new QFrame(topBar);
	sep->setObjectName(QStringLiteral("topSep"));
	sep->setFixedWidth(1);
	sep->setFixedHeight(18);
	topLayout->addWidget(devicesBtn);
	topLayout->addWidget(settingsBtn);
	topLayout->addWidget(sep);
	topLayout->addWidget(m_userButton);
	updateUserButton();
	outer->addWidget(topBar);

	auto *root = new QHBoxLayout();
	root->setContentsMargins(0, 0, 0, 0);
	root->setSpacing(14);

	// 左栏：设备列表
	auto *side = new QWidget(central);
	side->setObjectName(QStringLiteral("pane"));
	auto *sideLayout = new QVBoxLayout(side);
	sideLayout->setContentsMargins(0, 0, 0, 0);
	sideLayout->setSpacing(0);

	auto *sideHead = new QWidget(side);
	sideHead->setObjectName(QStringLiteral("paneHead"));
	auto *sideHeadLayout = new QHBoxLayout(sideHead);
	sideHeadLayout->setContentsMargins(16, 14, 10, 10);
	sideHeadLayout->setSpacing(2);
	m_deviceCountLabel = new QLabel(QStringLiteral("共 0 台设备"), sideHead);
	m_deviceCountLabel->setObjectName(QStringLiteral("deviceCountLabel"));
	m_refreshButton = new SpinToolButton(sideHead);
	m_refreshButton->setObjectName(QStringLiteral("iconBtn"));
	m_refreshButton->setText(QStringLiteral("↻"));
	m_refreshButton->setToolTip(QStringLiteral("立即同步并刷新设备列表"));
	sideHeadLayout->addWidget(m_deviceCountLabel, 1);
	sideHeadLayout->addWidget(m_refreshButton);
	sideLayout->addWidget(sideHead);

	m_deviceList = new QListWidget(side);
	m_deviceList->setObjectName(QStringLiteral("deviceList"));
	m_deviceList->setItemDelegate(new DeviceDelegate(m_deviceList));
	m_deviceList->setSelectionMode(QAbstractItemView::SingleSelection);
	m_deviceList->setContextMenuPolicy(Qt::CustomContextMenu);
	sideLayout->addWidget(m_deviceList, 1);
	root->addWidget(side, 1);

	// 右栏：选中设备的剪贴板记录卡片流
	auto *hist = new QWidget(central);
	hist->setObjectName(QStringLiteral("pane"));
	auto *histLayout = new QVBoxLayout(hist);
	histLayout->setContentsMargins(0, 0, 0, 0);
	histLayout->setSpacing(0);

	auto *histHead = new QWidget(hist);
	histHead->setObjectName(QStringLiteral("histHead"));
	auto *headLayout = new QHBoxLayout(histHead);
	headLayout->setContentsMargins(24, 18, 20, 14);
	headLayout->setSpacing(12);
	auto *titleBox = new QVBoxLayout();
	titleBox->setSpacing(4);
	m_histTitle = new QLabel(QStringLiteral("剪贴板"), histHead);
	m_histTitle->setObjectName(QStringLiteral("histTitle"));
	m_histMeta = new QLabel(histHead);
	m_histMeta->setObjectName(QStringLiteral("histMeta"));
	titleBox->addWidget(m_histTitle);
	titleBox->addWidget(m_histMeta);

	auto *headActions = new QHBoxLayout();
	headActions->setSpacing(8);
	m_readClipButton = new QPushButton(QStringLiteral("读取剪贴板"), histHead);
	m_readClipButton->setObjectName(QStringLiteral("pillGhost"));
	m_readClipButton->setToolTip(QStringLiteral("读取本机剪贴板并同步（也可按 Ctrl+V 粘贴）"));
	m_newButton = new QPushButton(QStringLiteral("+ 新建"), histHead);
	m_newButton->setObjectName(QStringLiteral("pillPrimary"));
	m_newButton->setToolTip(QStringLiteral("手动新建一条剪贴板记录"));
	headActions->addWidget(m_readClipButton);
	headActions->addWidget(m_newButton);
	headLayout->addLayout(titleBox, 1);
	headLayout->addLayout(headActions);
	histLayout->addWidget(histHead);

	m_cardsScroll = new QScrollArea(hist);
	m_cardsScroll->setObjectName(QStringLiteral("cardsScroll"));
	m_cardsScroll->setWidgetResizable(true);
	m_cardsScroll->setFrameShape(QFrame::NoFrame);
	m_cardsHost = new QWidget(m_cardsScroll);
	m_cardsHost->setObjectName(QStringLiteral("cardsHost"));
	m_cardsLayout = new QVBoxLayout(m_cardsHost);
	m_cardsLayout->setContentsMargins(20, 16, 20, 16);
	m_cardsLayout->setSpacing(10);
	m_cardsScroll->setWidget(m_cardsHost);
	histLayout->addWidget(m_cardsScroll, 1);

	m_composeWidget = new QWidget(hist);
	m_composeWidget->setObjectName(QStringLiteral("composeWidget"));
	auto *composeLayout = new QVBoxLayout(m_composeWidget);
	composeLayout->setContentsMargins(24, 16, 24, 16);
	m_composeEdit = new QPlainTextEdit(m_composeWidget);
	m_composeEdit->setObjectName(QStringLiteral("composeEdit"));
	m_composeEdit->setPlaceholderText(QStringLiteral("输入或粘贴要同步的内容…"));
	composeLayout->addWidget(m_composeEdit, 1);
	m_composeCount = new QLabel(QStringLiteral("0 字"), m_composeWidget);
	m_composeCount->setObjectName(QStringLiteral("composeCount"));
	m_composeCount->setAlignment(Qt::AlignRight);
	composeLayout->addWidget(m_composeCount);
	m_composeWidget->hide();
	histLayout->addWidget(m_composeWidget, 1);

	m_browseFoot = new QWidget(hist);
	m_browseFoot->setObjectName(QStringLiteral("browseFoot"));
	auto *browseFootLayout = new QHBoxLayout(m_browseFoot);
	browseFootLayout->setContentsMargins(20, 10, 20, 10);
	browseFootLayout->setSpacing(10);
	browseFootLayout->addStretch(1);
	m_clearButton = new QPushButton(QStringLiteral("清空"), m_browseFoot);
	m_clearButton->setObjectName(QStringLiteral("clearBtn"));
	browseFootLayout->addWidget(m_clearButton);
	histLayout->addWidget(m_browseFoot);

	m_composeFoot = new QWidget(hist);
	m_composeFoot->setObjectName(QStringLiteral("composeFoot"));
	auto *composeFootLayout = new QHBoxLayout(m_composeFoot);
	composeFootLayout->setContentsMargins(20, 10, 20, 10);
	auto *footHint = new QLabel(QStringLiteral("保存后将同步到所有登录设备"), m_composeFoot);
	footHint->setObjectName(QStringLiteral("hintText"));
	auto *cancelButton = new QPushButton(QStringLiteral("取消"), m_composeFoot);
	cancelButton->setObjectName(QStringLiteral("textBtn"));
	auto *saveButton = new QPushButton(QStringLiteral("保存"), m_composeFoot);
	saveButton->setObjectName(QStringLiteral("pillPrimary"));
	composeFootLayout->addWidget(footHint, 1);
	composeFootLayout->addWidget(cancelButton);
	composeFootLayout->addWidget(saveButton);
	m_composeFoot->hide();
	histLayout->addWidget(m_composeFoot);

	root->addWidget(hist, 3);
	outer->addLayout(root, 1);

	connect(m_deviceList, &QListWidget::currentRowChanged, this, [this](int) {
		// 搜索为全局模式，切换设备时清空搜索词回到按设备浏览
		if (m_search && !m_search->text().isEmpty()) clearSearch(false);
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
	connect(m_refreshButton, &QToolButton::clicked, this, [this] {
		m_refreshButton->spin();
		m_sync->refreshNow();
		loadDevices();
		loadHistory(true);
	});
	connect(m_readClipButton, &QPushButton::clicked, this,
			[this] { m_sync->pushText(QGuiApplication::clipboard()->text()); });
	connect(m_newButton, &QPushButton::clicked, this, &MainWindow::enterComposeMode);
	connect(cancelButton, &QPushButton::clicked, this, &MainWindow::exitComposeMode);
	connect(saveButton, &QPushButton::clicked, this, &MainWindow::saveCompose);
	connect(m_composeEdit, &QPlainTextEdit::textChanged, this, [this] {
		m_composeCount->setText(QStringLiteral("%1 字").arg(m_composeEdit->toPlainText().length()));
	});
	connect(m_clearButton, &QPushButton::clicked, this, &MainWindow::clearVisible);
	connect(devicesBtn, &QPushButton::clicked, this, &MainWindow::openDevices);
	connect(settingsBtn, &QPushButton::clicked, this, &MainWindow::openSettings);
	connect(m_userButton, &QPushButton::clicked, this, &MainWindow::openAccount);

	auto *findShortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+F")), this);
	connect(findShortcut, &QShortcut::activated, this, [this] {
		m_search->setFocus();
		m_search->selectAll();
	});
	auto *escapeShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), this);
	connect(escapeShortcut, &QShortcut::activated, this, [this] {
		if (!m_search->text().isEmpty()) clearSearch();
		else m_search->clearFocus();
	});
}

void MainWindow::clearSearch(bool reload) {
	if (!m_search->text().isEmpty()) {
		QSignalBlocker blocker(m_search);
		m_search->clear();
	}
	if (reload) loadHistory(true);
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
		loadDevices(false);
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
}

void MainWindow::showStatus(const QString &) {
	// 底部状态栏已移除，自动同步配置统一在「设置」中管理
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
	updateUserButton();
	m_api->getMe([this](const ApiClient::Result &result) {
		if (!result.ok) return;
		const QString username = result.data.value(QStringLiteral("user")).toObject()
									 .value(QStringLiteral("username")).toString();
		if (!username.isEmpty()) {
			AppSettings::instance().setUsername(username);
			updateUserButton();
		}
	});
	showStatus(QStringLiteral("%1 @ %2").arg(settings.username(), settings.server()));
	setSyncEnabled(true);
	loadDevices();
	// 启动/进入主界面后向服务端认证本机设备 ID：已登记则绑定当前会话，跨账号占用则重新生成
	m_api->registerDevice(AppSettings::instance().deviceId(), AppSettings::instance().deviceName(),
						  [this](const ApiClient::Result &result) {
							  if (result.ok) return;
							  if (result.status == 409 &&
								  result.data.value(QStringLiteral("code")).toString() ==
									  QStringLiteral("DEVICE_ID_CONFLICT")) {
								  AppSettings::instance().regenerateDeviceId();
								  m_api->registerDevice(AppSettings::instance().deviceId(),
														AppSettings::instance().deviceName(),
														[](const ApiClient::Result &) {});
							  }
						  });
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
	updateUserButton();
	showStatus(QStringLiteral("登录已过期"));
	AppDialog::info(this, QStringLiteral("登录已过期"),
					QStringLiteral("登录已过期，请重新登录"));
	showLogin();
}

void MainWindow::loadDevices(bool reloadHistory) {
	m_api->getDevices([this, reloadHistory](const ApiClient::Result &result) {
		if (!result.ok) return;
		const QString previous = deviceFilter();
		const QString previousId = deviceFilterId();
		const int oldRow = m_deviceList->currentRow();
		m_currentSessionId = result.data.value(QStringLiteral("current_session_id")).toString();
		m_currentDeviceName.clear();
		m_currentDeviceId.clear();
		{
			QSignalBlocker blocker(m_deviceList);
			m_deviceList->clear();
		}

		const auto devices = result.data.value(QStringLiteral("devices")).toArray();
		m_deviceCountLabel->setText(QStringLiteral("共 %1 台设备").arg(devices.size()));
		int selectIndex = 0;
		for (const auto &value : devices) {
			const QJsonObject obj = value.toObject();
			QString name = obj.value(QStringLiteral("device")).toString();
			if (name.isEmpty()) name = QStringLiteral("未命名设备");
			const QString deviceId = obj.value(QStringLiteral("device_id")).toString();
			const bool current = obj.value(QStringLiteral("current")).toBool();
			if (current) {
				m_currentDeviceName = name;
				m_currentDeviceId = deviceId;
			}
			const QString clientLabel = clientLabelOf(obj.value(QStringLiteral("client")).toString());
			QString meta = clientLabel;
			if (current) meta += QStringLiteral(" · 当前设备");
			const QString loginAt = obj.value(QStringLiteral("last_login_at")).toString();
			if (!loginAt.isEmpty()) {
				meta += QStringLiteral(" · 最近登录 ") + relativeLogin(loginAt);
			}

			QStringList sessionIds;
			const auto sessionArray = obj.value(QStringLiteral("session_ids")).toArray();
			for (const auto &sid : sessionArray) {
				const QString id = sid.toString();
				if (!id.isEmpty() && id != m_currentSessionId) sessionIds.append(id);
			}

			auto *item = new QListWidgetItem(name);
			item->setData(Qt::UserRole, name);
			item->setData(Qt::UserRole + 1, sessionIds);
			item->setData(Qt::UserRole + 2, meta);
			item->setData(Qt::UserRole + 3, deviceId);
			item->setToolTip(name + QStringLiteral("\n") + meta);
			m_deviceList->addItem(item);
			// 优先按设备 ID 还原选中项，同名设备互不混淆
			if (!previousId.isEmpty() && deviceId == previousId) selectIndex = m_deviceList->count() - 1;
			else if (previousId.isEmpty() && !previous.isEmpty() && name == previous)
				selectIndex = m_deviceList->count() - 1;
			else if (!previous.isEmpty() && previousId.isEmpty() && current && name == previous)
				selectIndex = m_deviceList->count() - 1;
			if (current && previous.isEmpty()) selectIndex = m_deviceList->count() - 1;
		}
		if (m_deviceList->count() > 0) {
			m_deviceList->setCurrentRow(selectIndex, QItemSelectionModel::ClearAndSelect);
		}
		// 行号未变化时不会触发 currentRowChanged，需主动刷新历史
		if (reloadHistory && m_deviceList->currentRow() == oldRow) loadHistory(true);
	});
}

void MainWindow::showDeviceMenu(const QPoint &pos) {
	QListWidgetItem *item = m_deviceList->itemAt(pos);
	if (!item) return;
	const QString deviceName = item->data(Qt::UserRole).toString();
	if (deviceName.isEmpty()) return;

	const QStringList sessionIds = item->data(Qt::UserRole + 1).toStringList();
	QMenu menu(m_deviceList);
	QAction *title = menu.addAction(deviceName);
	title->setEnabled(false);
	menu.addSeparator();
	QAction *removeAction = menu.addAction(QStringLiteral("移除设备"));
	removeAction->setEnabled(!sessionIds.isEmpty());
	if (sessionIds.isEmpty()) {
		removeAction->setToolTip(QStringLiteral("当前设备请通过顶部用户名 →「退出登录」下线"));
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
	if (!AppDialog::confirm(this, QStringLiteral("移除设备"), tip, QStringLiteral("移除"), true)) return;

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
				showStatus(QStringLiteral("移除失败：") + state->error);
			} else {
				showStatus(QStringLiteral("已移除设备；删除会话 %1 个，剪贴板记录 %2 条")
							   .arg(state->deleted)
							   .arg(state->clipsDeleted));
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
	if (!m_deviceList || m_deviceList->currentRow() < 0) return QString();
	QListWidgetItem *item = m_deviceList->currentItem();
	return item ? item->data(Qt::UserRole).toString() : QString();
}

QString MainWindow::deviceFilterId() const {
	if (!m_deviceList || m_deviceList->currentRow() < 0) return QString();
	QListWidgetItem *item = m_deviceList->currentItem();
	return item ? item->data(Qt::UserRole + 3).toString() : QString();
}

void MainWindow::loadHistory(bool reset) {
	const int requestId = ++m_historyRequestId;
	const qint64 before = reset ? 0 : m_before;
	const QString keyword = m_search ? m_search->text().trimmed() : QString();
	// 搜索为全局模式：跨所有设备按关键词检索，忽略当前设备筛选
	const QString device = keyword.isEmpty() ? deviceFilter() : QString();
	const QString deviceId = keyword.isEmpty() ? deviceFilterId() : QString();
	m_api->getHistory(PAGE_SIZE, before, device, deviceId, keyword,
					  [this, reset, requestId](const ApiClient::Result &result) {
		if (requestId != m_historyRequestId) return; // 丢弃过期响应
		if (!result.ok) {
			showStatus(QStringLiteral("加载失败：") + result.error);
			return;
		}
		if (reset) {
			m_items.clear();
			m_before = 0;
			m_cardsScroll->verticalScrollBar()->setValue(0);
		}
		const auto items = result.data.value(QStringLiteral("items")).toArray();
		for (const auto &value : items) {
			const ClipItem item = ClipItem::fromJson(value.toObject());
			if (item.id <= 0) continue;
			m_items.push_back(item);
			m_before = item.id;
		}
		m_hasMore = result.data.value(QStringLiteral("hasMore")).toBool();
		refreshList();
	});
}

void MainWindow::refreshList() {
	// 清空卡片
	while (QLayoutItem *child = m_cardsLayout->takeAt(0)) {
		if (QWidget *w = child->widget()) w->deleteLater();
		delete child;
	}
	const QString keyword = m_search ? m_search->text().trimmed() : QString();
	int shown = 0;
	for (const auto &item : m_items) {
		if (!keyword.isEmpty() &&
			!item.content.contains(keyword, Qt::CaseInsensitive) &&
			!item.device.contains(keyword, Qt::CaseInsensitive))
			continue;
		++shown;
		m_cardsLayout->addWidget(new HistoryCard(
			item,
			[this](qint64 id) { copyItem(id); },
			[this](qint64 id) { exportItem(id); },
			[this](qint64 id) { deleteItem(id); },
			m_cardsHost));
	}
	if (m_hasMore && keyword.isEmpty()) {
		auto *more = new QPushButton(QStringLiteral("加载更多"), m_cardsHost);
		more->setObjectName(QStringLiteral("loadMoreBtn"));
		connect(more, &QPushButton::clicked, this, [this] { loadHistory(false); });
		m_cardsLayout->addWidget(more);
	}
	if (shown == 0) {
		auto *empty = new QLabel(keyword.isEmpty() ? QStringLiteral("该设备暂无剪贴板内容")
													 : QStringLiteral("没有匹配的记录"),
								m_cardsHost);
		empty->setObjectName(QStringLiteral("cardMeta"));
		empty->setAlignment(Qt::AlignCenter);
		empty->setMinimumHeight(120);
		m_cardsLayout->addWidget(empty);
	}
	m_cardsLayout->addStretch(1);
	updateHeader();
}

void MainWindow::updateHeader() {
	if (m_mode == ViewMode::Compose) {
		m_histTitle->setText(QStringLiteral("新建剪贴板"));
		m_histMeta->setText(QStringLiteral("来源：Windows 桌面端 · %1")
								.arg(m_currentDeviceName.isEmpty() ? QStringLiteral("本机") : m_currentDeviceName));
		return;
	}
	const QString keyword = m_search ? m_search->text().trimmed() : QString();
	const QString device = deviceFilter();
	const QString deviceId = deviceFilterId();
	const bool isCurrentDevice =
		!m_currentDeviceId.isEmpty() ? deviceId == m_currentDeviceId : device == m_currentDeviceName;
	const bool canAdd = keyword.isEmpty() && !device.isEmpty() && isCurrentDevice;
	m_readClipButton->setVisible(canAdd);
	m_newButton->setVisible(canAdd);
	m_clearButton->setEnabled(keyword.isEmpty() && !device.isEmpty());

	if (!keyword.isEmpty()) {
		m_histTitle->setText(QStringLiteral("搜索结果"));
		m_histMeta->setText(QStringLiteral("搜索「%1」· 匹配 %2 条记录")
							   .arg(keyword, QString::number(m_items.size())));
		return;
	}
	m_histTitle->setText(device.isEmpty() ? QStringLiteral("剪贴板")
										   : QStringLiteral("%1 的剪贴板").arg(device));
	QString sub = m_hasMore ? QStringLiteral("已加载 %1 条记录").arg(m_items.size())
							: QStringLiteral("共 %1 条记录").arg(m_items.size());
	if (!device.isEmpty() && !canAdd) sub += QStringLiteral(" · 仅查看");
	m_histMeta->setText(sub);
}

void MainWindow::enterComposeMode() {
	m_mode = ViewMode::Compose;
	m_composeEdit->clear();
	m_composeCount->setText(QStringLiteral("0 字"));
	clearSearch(false);
	m_search->setDisabled(true);
	m_cardsScroll->hide();
	m_browseFoot->hide();
	m_composeWidget->show();
	m_composeFoot->show();
	updateHeader();
	m_composeEdit->setFocus();
}

void MainWindow::exitComposeMode() {
	m_mode = ViewMode::Browse;
	m_search->setEnabled(true);
	m_composeWidget->hide();
	m_composeFoot->hide();
	m_cardsScroll->show();
	m_browseFoot->show();
	loadHistory(true);
	updateHeader();
}

void MainWindow::saveCompose() {
	const QString text = m_composeEdit->toPlainText();
	if (text.trimmed().isEmpty()) {
		showStatus(QStringLiteral("请输入要同步的内容"));
		return;
	}
	m_sync->pushText(text);
	exitComposeMode();
}

ClipItem MainWindow::itemById(qint64 id) const {
	for (const auto &item : m_items) {
		if (item.id == id) return item;
	}
	return {};
}

void MainWindow::copyItem(qint64 id) {
	const ClipItem item = itemById(id);
	if (item.id <= 0) return;
	m_sync->applyToLocalClipboard(item.content);
	showStatus(QStringLiteral("已复制到本机剪贴板"));
}

void MainWindow::exportItem(qint64 id) {
	const ClipItem item = itemById(id);
	if (item.id <= 0) return;
	const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("导出记录"),
													  QStringLiteral("clip-%1.txt").arg(item.id),
													  QStringLiteral("文本文件 (*.txt);;所有文件 (*)"));
	if (path.isEmpty()) return;
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		AppDialog::warning(this, QStringLiteral("导出失败"), file.errorString());
		return;
	}
	file.write(item.content.toUtf8());
	file.close();
	showStatus(QStringLiteral("已导出到 ") + path);
}

void MainWindow::deleteItem(qint64 id) {
	if (id <= 0) return;
	if (!AppDialog::confirm(this, QStringLiteral("删除记录"),
							QStringLiteral("确定删除这条剪贴板记录吗？"), QStringLiteral("删除"), true))
		return;
	m_api->deleteClip(id, QString(), QString(), [this](const ApiClient::Result &result) {
		if (!result.ok) {
			showStatus(QStringLiteral("删除失败：") + result.error);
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
	if (!AppDialog::confirm(this, QStringLiteral("清空记录"), tip, QStringLiteral("清空"), true)) return;
	m_api->deleteClip(0, device, deviceFilterId(), [this](const ApiClient::Result &result) {
		if (!result.ok) {
			showStatus(QStringLiteral("清空失败：") + result.error);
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
		updateUserButton();
		showLogin();
	} else {
		loadHistory(true);
	}
}

void MainWindow::updateUserButton() {
	if (!m_userButton) return;
	const QString username = AppSettings::instance().username();
	m_userButton->setText(username.isEmpty() ? QStringLiteral("账号") : username);
	m_userButton->setToolTip(username.isEmpty()
								 ? QStringLiteral("账号：登录 / 修改密码 / 绑定邮箱 / 退出登录")
								 : QStringLiteral("%1 · 修改密码 / 绑定邮箱 / 退出登录").arg(username));
}

void MainWindow::openAccount() {
	AccountDialog dialog(m_api, this);
	connect(&dialog, &AccountDialog::logoutRequested, this, &MainWindow::doLogout);
	dialog.exec();
	updateUserButton();
}

void MainWindow::doLogout() {
	m_api->logout([this](const ApiClient::Result &) {
		if (m_heartbeatTimer) m_heartbeatTimer->stop();
		m_sync->stop();
		updateSyncAction();
		AppSettings::instance().clearSession();
		m_api->setToken(QString());
		updateUserButton();
		showStatus(QStringLiteral("未登录"));
		while (QLayoutItem *child = m_cardsLayout->takeAt(0)) {
			if (QWidget *w = child->widget()) w->deleteLater();
			delete child;
		}
		m_items.clear();
		m_currentDeviceId.clear();
		m_deviceList->clear();
		updateHeader();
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
