#include "LoginDialog.h"

#include "ApiClient.h"
#include "AppSettings.h"

#include <QDesktopServices>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

#include <functional>
#include <memory>

namespace {

QLabel *fieldLabel(const QString &text, QWidget *parent) {
	auto *label = new QLabel(text, parent);
	label->setObjectName(QStringLiteral("loginLabel"));
	return label;
}

QFormLayout *makeForm() {
	auto *form = new QFormLayout();
	form->setContentsMargins(0, 0, 0, 0);
	form->setHorizontalSpacing(16);
	form->setVerticalSpacing(10);
	form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
	form->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
	return form;
}

}  // namespace

LoginDialog::LoginDialog(ApiClient *api, QWidget *parent)
	: QDialog(parent), m_api(api) {
	setObjectName(QStringLiteral("loginDialogRoot"));
	setWindowTitle(QStringLiteral("ZETAI剪切板 · 登录"));
	setWindowIcon(QIcon(QStringLiteral(":/icon.png")));
	setMinimumWidth(480);
	setStyleSheet(QString::fromUtf8(R"(
#loginDialogRoot { background: #ffffff; }
#loginTitle { font-size: 20px; font-weight: 700; color: #0b0b0b; }
#loginSubtitle { font-size: 12px; color: #757575; }
#loginLabel { font-size: 13px; font-weight: 600; color: #0b0b0b; }
#loginInput { background: #fafafa; border: 1px solid #e3e3e3; border-radius: 10px; padding: 7px 12px; font-size: 13px; color: #0b0b0b; }
#loginInput:focus { border-color: #c9c9c9; background: #ffffff; outline: none; }
#loginCard { background: #fafafa; border: 1px solid #e8e8e8; border-radius: 14px; }
#loginCardTitle { font-size: 13px; font-weight: 700; color: #0b0b0b; }
#loginHint { font-size: 12px; color: #757575; }
#loginPillPrimary { background: #111111; color: #ffffff; border: none; border-radius: 15px; padding: 7px 22px; font-size: 13px; font-weight: 600; }
#loginPillPrimary:hover:enabled { background: #000000; }
#loginPillPrimary:disabled { background: #d9d9d9; color: #ffffff; }
#loginPillGhost { background: #ffffff; color: #0b0b0b; border: 1px solid #e3e3e3; border-radius: 15px; padding: 6px 18px; font-size: 13px; font-weight: 600; }
#loginPillGhost:hover:enabled { background: #f6f6f6; }
#loginPillGhost:disabled { color: #b5b5b5; }
#loginLink { background: transparent; border: none; color: #0b0b0b; font-size: 12px; font-weight: 600; padding: 2px 2px; }
#loginLink:hover { color: #555555; }
#loginLinkDot { font-size: 12px; color: #b5b5b5; }
)"));
	setupUi();

	const auto &settings = AppSettings::instance();
	m_server->setText(settings.server());
	m_device->setText(settings.deviceName());
	if (!settings.username().isEmpty()) m_username->setText(settings.username());
	updateLinks();
	testServer();
}

void LoginDialog::setupUi() {
	auto *root = new QVBoxLayout(this);
	root->setContentsMargins(24, 20, 24, 18);
	root->setSpacing(14);

	// 顶部标识
	auto *header = new QHBoxLayout();
	header->setSpacing(10);
	auto *logo = new QLabel(this);
	logo->setPixmap(QIcon(QStringLiteral(":/icon.png")).pixmap(36, 36));
	logo->setFixedSize(36, 36);
	auto *titleCol = new QVBoxLayout();
	titleCol->setSpacing(2);
	auto *title = new QLabel(QStringLiteral("ZETAI剪切板"), this);
	title->setObjectName(QStringLiteral("loginTitle"));
	auto *subtitle = new QLabel(QStringLiteral("登录后即可在电脑上同步剪贴板内容"), this);
	subtitle->setObjectName(QStringLiteral("loginSubtitle"));
	titleCol->addWidget(title);
	titleCol->addWidget(subtitle);
	header->addWidget(logo, 0, Qt::AlignVCenter);
	header->addLayout(titleCol, 1);
	root->addLayout(header);

	// 服务器与设备名
	auto *serverCard = new QFrame(this);
	serverCard->setObjectName(QStringLiteral("loginCard"));
	auto *serverLayout = new QVBoxLayout(serverCard);
	serverLayout->setContentsMargins(18, 14, 18, 14);
	serverLayout->setSpacing(12);
	auto *serverTitle = new QLabel(QStringLiteral("服务器"), serverCard);
	serverTitle->setObjectName(QStringLiteral("loginCardTitle"));
	serverLayout->addWidget(serverTitle);

	m_server = new QLineEdit(serverCard);
	m_server->setObjectName(QStringLiteral("loginInput"));
	m_server->setPlaceholderText(QStringLiteral("https://clipboard.zetai.site"));
	m_device = new QLineEdit(serverCard);
	m_device->setObjectName(QStringLiteral("loginInput"));
	m_device->setPlaceholderText(QStringLiteral("用于在其他设备区分来源"));
	auto *serverForm = makeForm();
	serverForm->addRow(fieldLabel(QStringLiteral("服务器地址"), serverCard), m_server);
	serverForm->addRow(fieldLabel(QStringLiteral("设备名称"), serverCard), m_device);
	serverLayout->addLayout(serverForm);

	auto *testRow = new QHBoxLayout();
	testRow->setSpacing(10);
	m_testButton = new QPushButton(QStringLiteral("连接测试"), serverCard);
	m_testButton->setObjectName(QStringLiteral("loginPillGhost"));
	m_testButton->setCursor(Qt::PointingHandCursor);
	m_hint = new QLabel(QStringLiteral("正在检测服务器…"), serverCard);
	m_hint->setObjectName(QStringLiteral("loginHint"));
	m_hint->setWordWrap(true);
	testRow->addWidget(m_testButton);
	testRow->addWidget(m_hint, 1);
	serverLayout->addLayout(testRow);
	root->addWidget(serverCard);

	// 账号登录
	auto *loginCard = new QFrame(this);
	loginCard->setObjectName(QStringLiteral("loginCard"));
	auto *loginLayout = new QVBoxLayout(loginCard);
	loginLayout->setContentsMargins(18, 14, 18, 14);
	loginLayout->setSpacing(12);
	auto *loginTitle = new QLabel(QStringLiteral("账号登录"), loginCard);
	loginTitle->setObjectName(QStringLiteral("loginCardTitle"));
	loginLayout->addWidget(loginTitle);

	m_username = new QLineEdit(loginCard);
	m_username->setObjectName(QStringLiteral("loginInput"));
	m_username->setPlaceholderText(QStringLiteral("用户名或邮箱"));
	m_password = new QLineEdit(loginCard);
	m_password->setObjectName(QStringLiteral("loginInput"));
	m_password->setEchoMode(QLineEdit::Password);
	m_password->setPlaceholderText(QStringLiteral("登录密码"));
	auto *loginForm = makeForm();
	loginForm->addRow(fieldLabel(QStringLiteral("账号"), loginCard), m_username);
	loginForm->addRow(fieldLabel(QStringLiteral("密码"), loginCard), m_password);
	loginLayout->addLayout(loginForm);

	m_loginButton = new QPushButton(QStringLiteral("登录"), loginCard);
	m_loginButton->setObjectName(QStringLiteral("loginPillPrimary"));
	m_loginButton->setCursor(Qt::PointingHandCursor);
	m_loginButton->setDefault(true);
	m_loginButton->setFixedWidth(200);
	loginLayout->addWidget(m_loginButton, 0, Qt::AlignHCenter);
	root->addWidget(loginCard);

	// 底部：网页端超链接
	auto *foot = new QHBoxLayout();
	foot->setSpacing(6);
	foot->addStretch(1);

	auto makeLink = [this](const QString &text) {
		auto *button = new QPushButton(text, this);
		button->setObjectName(QStringLiteral("loginLink"));
		button->setCursor(Qt::PointingHandCursor);
		button->setFlat(true);
		button->setFocusPolicy(Qt::NoFocus);
		QFont font = button->font();
		font.setUnderline(true);
		button->setFont(font);
		return button;
	};
	m_forgotLink = makeLink(QStringLiteral("忘记密码？"));
	m_linkDot = new QLabel(QStringLiteral("·"), this);
	m_linkDot->setObjectName(QStringLiteral("loginLinkDot"));
	m_registerLink = makeLink(QStringLiteral("注册新账号"));
	foot->addWidget(m_forgotLink);
	foot->addWidget(m_linkDot);
	foot->addWidget(m_registerLink);
	root->addLayout(foot);

	connect(m_testButton, &QPushButton::clicked, this, &LoginDialog::testServer);
	connect(m_loginButton, &QPushButton::clicked, this, &LoginDialog::doLogin);
	connect(m_password, &QLineEdit::returnPressed, this, &LoginDialog::doLogin);
	connect(m_server, &QLineEdit::textChanged, this, &LoginDialog::updateLinks);
	connect(m_forgotLink, &QPushButton::clicked, this, [this] { openExternalPage(QStringLiteral("/reset")); });
	connect(m_registerLink, &QPushButton::clicked, this, [this] { openExternalPage(QStringLiteral("/register")); });
}

QString LoginDialog::baseUrl() const {
	QString server = m_server->text().trimmed();
	while (server.endsWith(QLatin1Char('/'))) server.chop(1);
	if (server.isEmpty()) server = AppSettings::instance().server();
	return server;
}

void LoginDialog::updateLinks() {
	const QString base = baseUrl();
	const QString key = QStringLiteral("在浏览器中打开网页端：");
	m_forgotLink->setToolTip(key + base + QStringLiteral("/reset"));
	m_registerLink->setToolTip(key + base + QStringLiteral("/register"));
}

void LoginDialog::openExternalPage(const QString &path) {
	QDesktopServices::openUrl(QUrl(baseUrl() + path));
}

void LoginDialog::setBusy(bool busy, const QString &hint) {
	m_busy = busy;
	m_loginButton->setEnabled(!busy);
	m_testButton->setEnabled(!busy);
	if (!hint.isEmpty()) m_hint->setText(hint);
}

void LoginDialog::applyConfig(const QJsonObject &config) {
	const bool allow = config.value(QStringLiteral("allow_registration")).toBool(true);
	const int maxLength = config.value(QStringLiteral("max_content_length")).toInt(100000);
	if (maxLength > 0) AppSettings::instance().setMaxContentLength(maxLength);
	// 未开放注册时隐藏注册链接
	m_registerLink->setVisible(allow);
	m_linkDot->setVisible(allow);
	setBusy(false, QStringLiteral("服务器可用 · 单条上限 %1 字符%2")
					   .arg(maxLength)
					   .arg(allow ? QString() : QStringLiteral(" · 未开放注册")));
}

void LoginDialog::testServer() {
	m_api->setServer(m_server->text());
	m_api->setToken(QString());
	setBusy(true, QStringLiteral("正在检测服务器…"));
	m_api->getConfig([this](const ApiClient::Result &result) {
		if (!result.ok) {
			// 服务器地址无法访问（域名错误、端口不通、超时等）时直接提示
			if (result.status == 0) setBusy(false, QStringLiteral("服务器地址无法访问"));
			else setBusy(false, QStringLiteral("连接失败：") + result.error);
			return;
		}
		applyConfig(result.data);
	});
}

void LoginDialog::saveSession(const QJsonObject &data) {
	const QString token = data.value(QStringLiteral("token")).toString();
	if (token.isEmpty()) {
		setBusy(false, QStringLiteral("登录成功但未返回令牌，请确认服务器版本"));
		return;
	}
	const QString user = data.value(QStringLiteral("user")).toObject().value(QStringLiteral("username")).toString();
	auto &settings = AppSettings::instance();
	settings.resetLastSeenId();
	settings.setServer(m_server->text());
	settings.setDeviceName(m_device->text().trimmed().isEmpty()
							   ? AppSettings::defaultDeviceName()
							   : m_device->text().trimmed());
	settings.setToken(token);
	settings.setUsername(user);
	m_api->setServer(settings.server());
	m_api->setToken(token);
	accept();
}

void LoginDialog::doLogin() {
	if (m_busy) return;
	const QString username = m_username->text().trimmed();
	const QString password = m_password->text();
	if (username.isEmpty() || password.isEmpty()) {
		m_hint->setText(QStringLiteral("请填写账号和密码"));
		return;
	}
	m_api->setServer(m_server->text());
	m_api->setToken(QString());
	m_retriedDevice = false;
	setBusy(true, QStringLiteral("正在登录…"));
	// 设备 ID 被其他账号占用（如配置被整机拷贝）时自动重新生成并重试一次
	auto attempt = std::make_shared<std::function<void()>>();
	*attempt = [this, username, password, attempt]() {
		const QString deviceId = AppSettings::instance().deviceId();
		m_api->login(username, password, m_device->text(), deviceId,
					 [this, attempt](const ApiClient::Result &result) {
						 if (!result.ok) {
							 const bool conflict =
								 result.status == 409 &&
								 result.data.value(QStringLiteral("code")).toString() ==
									 QStringLiteral("DEVICE_ID_CONFLICT");
							 if (conflict && !m_retriedDevice) {
								 m_retriedDevice = true;
								 AppSettings::instance().regenerateDeviceId();
								 (*attempt)();
								 return;
							 }
							 if (result.status == 0) {
								 setBusy(false, QStringLiteral("服务器地址无法访问"));
								 return;
							 }
							 setBusy(false, QStringLiteral("登录失败：") + result.error);
							 return;
						 }
						 saveSession(result.data);
					 });
	};
	(*attempt)();
}
