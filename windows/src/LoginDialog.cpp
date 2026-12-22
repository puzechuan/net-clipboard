#include "LoginDialog.h"

#include "ApiClient.h"
#include "AppSettings.h"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

LoginDialog::LoginDialog(ApiClient *api, QWidget *parent)
	: QDialog(parent), m_api(api) {
	setWindowTitle(QStringLiteral("ZETAI剪切板 · 登录"));
	setWindowIcon(QIcon(QStringLiteral(":/icon.png")));
	setMinimumWidth(460);
	setupUi();

	const auto &settings = AppSettings::instance();
	m_server->setText(settings.server());
	m_device->setText(settings.deviceName());
	if (!settings.username().isEmpty()) m_loginUser->setText(settings.username());
	testServer();
}

void LoginDialog::setupUi() {
	auto *root = new QVBoxLayout(this);
	auto *form = new QFormLayout();
	m_server = new QLineEdit(this);
	m_server->setPlaceholderText(QStringLiteral("https://clipboard.zetai.site"));
	m_device = new QLineEdit(this);
	m_device->setPlaceholderText(QStringLiteral("用于在其他设备区分来源"));
	form->addRow(QStringLiteral("服务器地址"), m_server);
	form->addRow(QStringLiteral("设备名称"), m_device);
	root->addLayout(form);

	auto *testRow = new QHBoxLayout();
	auto *testButton = new QPushButton(QStringLiteral("连接测试"), this);
	m_hint = new QLabel(QStringLiteral("正在检测服务器…"), this);
	m_hint->setWordWrap(true);
	testRow->addWidget(testButton);
	testRow->addWidget(m_hint, 1);
	root->addLayout(testRow);
	connect(testButton, &QPushButton::clicked, this, &LoginDialog::testServer);

	m_tabs = new QTabWidget(this);
	m_tabs->addTab(buildLoginTab(), QStringLiteral("登录"));
	m_tabs->addTab(buildRegisterTab(), QStringLiteral("注册"));
	m_tabs->addTab(buildResetTab(), QStringLiteral("找回密码"));
	root->addWidget(m_tabs);
}

QWidget *LoginDialog::buildLoginTab() {
	auto *page = new QWidget(this);
	auto *layout = new QVBoxLayout(page);
	auto *form = new QFormLayout();
	m_loginUser = new QLineEdit(page);
	m_loginUser->setPlaceholderText(QStringLiteral("用户名或邮箱"));
	m_loginPassword = new QLineEdit(page);
	m_loginPassword->setEchoMode(QLineEdit::Password);
	m_loginPassword->setPlaceholderText(QStringLiteral("登录密码"));
	form->addRow(QStringLiteral("账号"), m_loginUser);
	form->addRow(QStringLiteral("密码"), m_loginPassword);
	layout->addLayout(form);
	m_loginButton = new QPushButton(QStringLiteral("登录"), page);
	m_loginButton->setDefault(true);
	layout->addWidget(m_loginButton);
	layout->addStretch(1);
	connect(m_loginButton, &QPushButton::clicked, this, &LoginDialog::doLogin);
	connect(m_loginPassword, &QLineEdit::returnPressed, this, &LoginDialog::doLogin);
	return page;
}

QWidget *LoginDialog::buildRegisterTab() {
	auto *page = new QWidget(this);
	auto *layout = new QVBoxLayout(page);
	auto *form = new QFormLayout();
	m_regUser = new QLineEdit(page);
	m_regUser->setPlaceholderText(QStringLiteral("3-32 位字母、数字、下划线或短横线"));
	m_regEmail = new QLineEdit(page);
	m_regPassword = new QLineEdit(page);
	m_regPassword->setEchoMode(QLineEdit::Password);
	m_regPassword->setPlaceholderText(QStringLiteral("8-128 位"));
	m_regCode = new QLineEdit(page);
	m_regCode->setPlaceholderText(QStringLiteral("邮箱验证码"));
	auto *codeButton = new QPushButton(QStringLiteral("发送验证码"), page);
	auto *codeRow = new QHBoxLayout();
	codeRow->addWidget(m_regCode, 1);
	codeRow->addWidget(codeButton);
	form->addRow(QStringLiteral("用户名"), m_regUser);
	form->addRow(QStringLiteral("邮箱"), m_regEmail);
	form->addRow(QStringLiteral("密码"), m_regPassword);
	form->addRow(QStringLiteral("验证码"), codeRow);
	layout->addLayout(form);
	m_registerButton = new QPushButton(QStringLiteral("注册并登录"), page);
	layout->addWidget(m_registerButton);
	layout->addStretch(1);
	connect(codeButton, &QPushButton::clicked, this, &LoginDialog::sendRegisterCode);
	connect(m_registerButton, &QPushButton::clicked, this, &LoginDialog::doRegister);
	return page;
}

QWidget *LoginDialog::buildResetTab() {
	auto *page = new QWidget(this);
	auto *layout = new QVBoxLayout(page);
	auto *form = new QFormLayout();
	m_resetEmail = new QLineEdit(page);
	m_resetCode = new QLineEdit(page);
	m_resetPassword = new QLineEdit(page);
	m_resetPassword->setEchoMode(QLineEdit::Password);
	m_resetPassword->setPlaceholderText(QStringLiteral("8-128 位"));
	auto *codeButton = new QPushButton(QStringLiteral("发送验证码"), page);
	auto *codeRow = new QHBoxLayout();
	codeRow->addWidget(m_resetCode, 1);
	codeRow->addWidget(codeButton);
	form->addRow(QStringLiteral("注册邮箱"), m_resetEmail);
	form->addRow(QStringLiteral("验证码"), codeRow);
	form->addRow(QStringLiteral("新密码"), m_resetPassword);
	layout->addLayout(form);
	m_resetButton = new QPushButton(QStringLiteral("重置密码"), page);
	layout->addWidget(m_resetButton);
	auto *note = new QLabel(QStringLiteral("重置成功后该账号的所有登录会话都会失效。"), page);
	note->setWordWrap(true);
	layout->addWidget(note);
	layout->addStretch(1);
	connect(codeButton, &QPushButton::clicked, this, &LoginDialog::sendResetCode);
	connect(m_resetButton, &QPushButton::clicked, this, &LoginDialog::doResetPassword);
	return page;
}

void LoginDialog::setBusy(bool busy, const QString &hint) {
	m_busy = busy;
	m_loginButton->setEnabled(!busy);
	m_registerButton->setEnabled(!busy);
	m_resetButton->setEnabled(!busy);
	if (!hint.isEmpty()) m_hint->setText(hint);
}

void LoginDialog::applyConfig(const QJsonObject &config) {
	const bool allow = config.value(QStringLiteral("allow_registration")).toBool(true);
	const int maxLength = config.value(QStringLiteral("max_content_length")).toInt(100000);
	if (maxLength > 0) AppSettings::instance().setMaxContentLength(maxLength);
	m_tabs->setTabEnabled(1, allow);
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
			setBusy(false, QStringLiteral("连接失败：") + result.error);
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
	const QString username = m_loginUser->text().trimmed();
	const QString password = m_loginPassword->text();
	if (username.isEmpty() || password.isEmpty()) {
		m_hint->setText(QStringLiteral("请填写账号和密码"));
		return;
	}
	m_api->setServer(m_server->text());
	m_api->setToken(QString());
	setBusy(true, QStringLiteral("正在登录…"));
	m_api->login(username, password, m_device->text(), [this](const ApiClient::Result &result) {
		if (!result.ok) {
			setBusy(false, QStringLiteral("登录失败：") + result.error);
			return;
		}
		saveSession(result.data);
	});
}

void LoginDialog::sendRegisterCode() {
	if (m_busy) return;
	const QString email = m_regEmail->text().trimmed();
	if (email.isEmpty()) { m_hint->setText(QStringLiteral("请先填写邮箱")); return; }
	m_api->setServer(m_server->text());
	m_api->setToken(QString());
	setBusy(true, QStringLiteral("正在发送验证码…"));
	m_api->sendEmailCode(email, QStringLiteral("register"), [this](const ApiClient::Result &result) {
		setBusy(false, result.ok ? QStringLiteral("验证码已发送，请查看邮箱")
								 : QStringLiteral("发送失败：") + result.error);
	});
}

void LoginDialog::doRegister() {
	if (m_busy) return;
	if (m_regUser->text().trimmed().isEmpty() || m_regEmail->text().trimmed().isEmpty() ||
		m_regCode->text().trimmed().isEmpty() || m_regPassword->text().isEmpty()) {
		m_hint->setText(QStringLiteral("请填写完整的注册信息"));
		return;
	}
	m_api->setServer(m_server->text());
	m_api->setToken(QString());
	setBusy(true, QStringLiteral("正在注册…"));
	m_api->registerAccount(m_regUser->text().trimmed(), m_regEmail->text().trimmed(),
						   m_regCode->text().trimmed(), m_regPassword->text(), m_device->text(),
						   [this](const ApiClient::Result &result) {
							   if (!result.ok) {
								   setBusy(false, QStringLiteral("注册失败：") + result.error);
								   return;
							   }
							   saveSession(result.data);
						   });
}

void LoginDialog::sendResetCode() {
	if (m_busy) return;
	const QString email = m_resetEmail->text().trimmed();
	if (email.isEmpty()) { m_hint->setText(QStringLiteral("请先填写注册邮箱")); return; }
	m_api->setServer(m_server->text());
	m_api->setToken(QString());
	setBusy(true, QStringLiteral("正在发送验证码…"));
	m_api->sendEmailCode(email, QStringLiteral("reset"), [this](const ApiClient::Result &result) {
		setBusy(false, result.ok ? QStringLiteral("验证码已发送，请查看邮箱")
								 : QStringLiteral("发送失败：") + result.error);
	});
}

void LoginDialog::doResetPassword() {
	if (m_busy) return;
	if (m_resetEmail->text().trimmed().isEmpty() || m_resetCode->text().trimmed().isEmpty() ||
		m_resetPassword->text().isEmpty()) {
		m_hint->setText(QStringLiteral("请填写完整的重置信息"));
		return;
	}
	m_api->setServer(m_server->text());
	m_api->setToken(QString());
	setBusy(true, QStringLiteral("正在重置密码…"));
	m_api->resetPassword(m_resetEmail->text().trimmed(), m_resetCode->text().trimmed(),
						 m_resetPassword->text(), [this](const ApiClient::Result &result) {
							 if (!result.ok) {
								 setBusy(false, QStringLiteral("重置失败：") + result.error);
								 return;
							 }
							 m_tabs->setCurrentIndex(0);
							 setBusy(false, QStringLiteral("密码已重置，请用新密码登录"));
						 });
}
