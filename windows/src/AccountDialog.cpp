#include "AccountDialog.h"

#include "ApiClient.h"
#include "AppSettings.h"

#include <QDateTime>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QVBoxLayout>

namespace {
QString formatCreatedAt(const QString &createdAt) {
	QDateTime dt = QDateTime::fromString(createdAt, Qt::ISODateWithMs);
	if (!dt.isValid()) dt = QDateTime::fromString(createdAt, Qt::ISODate);
	if (!dt.isValid()) return createdAt;
	return dt.toLocalTime().toString(QStringLiteral("yyyy/MM/dd"));
}
}

AccountDialog::AccountDialog(ApiClient *api, QWidget *parent)
	: QDialog(parent), m_api(api) {
	setWindowTitle(QStringLiteral("账号"));
	setMinimumWidth(480);

	auto *root = new QVBoxLayout(this);
	root->setSpacing(12);

	// 当前登录身份：左侧账号信息，右侧退出登录
	auto *identity = new QGroupBox(QStringLiteral("当前登录身份"), this);
	auto *identityLayout = new QHBoxLayout(identity);
	identityLayout->setContentsMargins(14, 12, 14, 12);
	identityLayout->setSpacing(12);
	auto *infoLayout = new QVBoxLayout();
	infoLayout->setSpacing(4);
	m_usernameLabel = new QLabel(AppSettings::instance().username(), identity);
	m_usernameLabel->setStyleSheet(QStringLiteral("font-size: 18px; font-weight: 700; color: #0b0b0b;"));
	m_metaLabel = new QLabel(QStringLiteral("正在加载账号信息…"), identity);
	m_metaLabel->setStyleSheet(QStringLiteral("font-size: 12px; color: #757575;"));
	m_metaLabel->setWordWrap(true);
	infoLayout->addWidget(m_usernameLabel);
	infoLayout->addWidget(m_metaLabel);
	identityLayout->addLayout(infoLayout, 1);
	auto *logoutButton = new QPushButton(QStringLiteral("退出登录"), identity);
	logoutButton->setStyleSheet(QStringLiteral("color: #dd3333; font-weight: 600; padding: 6px 14px;"));
	logoutButton->setFixedWidth(96);
	identityLayout->addWidget(logoutButton, 0, Qt::AlignVCenter);
	root->addWidget(identity);

	// 修改密码：验证码发到绑定邮箱，成功后当前会话保持登录
	auto *passwordBox = new QGroupBox(QStringLiteral("修改密码"), this);
	auto *passwordForm = new QFormLayout(passwordBox);
	m_passwordCode = new QLineEdit(passwordBox);
	m_passwordCode->setPlaceholderText(QStringLiteral("绑定邮箱收到的 6 位验证码"));
	m_sendPasswordCode = new QPushButton(QStringLiteral("发送验证码"), passwordBox);
	auto *passwordCodeRow = new QHBoxLayout();
	passwordCodeRow->addWidget(m_passwordCode, 1);
	passwordCodeRow->addWidget(m_sendPasswordCode);
	m_newPassword = new QLineEdit(passwordBox);
	m_newPassword->setEchoMode(QLineEdit::Password);
	m_newPassword->setPlaceholderText(QStringLiteral("新密码（8-128 位）"));
	m_confirmPassword = new QLineEdit(passwordBox);
	m_confirmPassword->setEchoMode(QLineEdit::Password);
	m_confirmPassword->setPlaceholderText(QStringLiteral("再次输入新密码"));
	m_changePasswordButton = new QPushButton(QStringLiteral("确认修改"), passwordBox);
	m_passwordHint = new QLabel(QStringLiteral("验证码将发送到绑定邮箱，修改密码仅影响登录密码，当前登录保持有效。"), passwordBox);
	m_passwordHint->setWordWrap(true);
	passwordForm->addRow(QStringLiteral("验证码"), passwordCodeRow);
	passwordForm->addRow(QStringLiteral("新密码"), m_newPassword);
	passwordForm->addRow(QStringLiteral("确认密码"), m_confirmPassword);
	passwordForm->addRow(m_changePasswordButton);
	passwordForm->addRow(m_passwordHint);
	root->addWidget(passwordBox);

	// 绑定 / 换绑邮箱：验证登录密码后向新邮箱发验证码
	auto *emailBox = new QGroupBox(QStringLiteral("绑定 / 换绑邮箱"), this);
	auto *emailForm = new QFormLayout(emailBox);
	m_emailPassword = new QLineEdit(emailBox);
	m_emailPassword->setEchoMode(QLineEdit::Password);
	m_emailPassword->setPlaceholderText(QStringLiteral("当前登录密码"));
	m_newEmail = new QLineEdit(emailBox);
	m_newEmail->setPlaceholderText(QStringLiteral("新邮箱地址"));
	m_emailCode = new QLineEdit(emailBox);
	m_emailCode->setPlaceholderText(QStringLiteral("新邮箱收到的 6 位验证码"));
	m_sendEmailCode = new QPushButton(QStringLiteral("发送验证码"), emailBox);
	auto *emailCodeRow = new QHBoxLayout();
	emailCodeRow->addWidget(m_emailCode, 1);
	emailCodeRow->addWidget(m_sendEmailCode);
	m_changeEmailButton = new QPushButton(QStringLiteral("确认换绑"), emailBox);
	m_emailHint = new QLabel(QStringLiteral("未绑定邮箱或原邮箱已弃用时，验证登录密码后可绑定新邮箱，验证码将发送到新邮箱。"), emailBox);
	m_emailHint->setWordWrap(true);
	emailForm->addRow(QStringLiteral("登录密码"), m_emailPassword);
	emailForm->addRow(QStringLiteral("新邮箱"), m_newEmail);
	emailForm->addRow(QStringLiteral("验证码"), emailCodeRow);
	emailForm->addRow(m_changeEmailButton);
	emailForm->addRow(m_emailHint);
	root->addWidget(emailBox);

	// 底部操作：关闭
	auto *foot = new QHBoxLayout();
	auto *closeButton = new QPushButton(QStringLiteral("关闭"), this);
	foot->addStretch(1);
	foot->addWidget(closeButton);
	root->addLayout(foot);

	connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
	connect(logoutButton, &QPushButton::clicked, this, [this] {
		emit logoutRequested();
		accept();
	});
	connect(m_sendPasswordCode, &QPushButton::clicked, this, &AccountDialog::sendPasswordCode);
	connect(m_changePasswordButton, &QPushButton::clicked, this, &AccountDialog::doChangePassword);
	connect(m_sendEmailCode, &QPushButton::clicked, this, &AccountDialog::sendEmailCode);
	connect(m_changeEmailButton, &QPushButton::clicked, this, &AccountDialog::doChangeEmail);

	loadMe();
}

void AccountDialog::loadMe() {
	QPointer<AccountDialog> guard(this);
	m_api->getMe([this, guard](const ApiClient::Result &result) {
		if (!guard) return;
		if (!result.ok) {
			m_metaLabel->setText(QStringLiteral("账号信息加载失败：") + result.error);
			return;
		}
		const QJsonObject user = result.data.value(QStringLiteral("user")).toObject();
		const QString username = user.value(QStringLiteral("username")).toString();
		if (!username.isEmpty()) {
			m_usernameLabel->setText(username);
			AppSettings::instance().setUsername(username);
		}
		const QString email = user.value(QStringLiteral("email")).toString();
		const QString role = user.value(QStringLiteral("is_admin")).toBool()
								 ? QStringLiteral("管理员")
								 : QStringLiteral("普通用户");
		QString meta = role + QStringLiteral(" · 绑定邮箱：") +
					   (email.isEmpty() ? QStringLiteral("未绑定") : email);
		const QString createdAt = formatCreatedAt(user.value(QStringLiteral("created_at")).toString());
		if (!createdAt.isEmpty()) meta += QStringLiteral(" · 注册于 ") + createdAt;
		m_metaLabel->setText(meta);
	});
}

void AccountDialog::setPasswordBusy(bool busy) {
	m_sendPasswordCode->setEnabled(!busy);
	m_changePasswordButton->setEnabled(!busy);
}

void AccountDialog::sendPasswordCode() {
	m_passwordHint->setText(QStringLiteral("正在发送验证码…"));
	setPasswordBusy(true);
	QPointer<AccountDialog> guard(this);
	m_api->sendChangePasswordCode([this, guard](const ApiClient::Result &result) {
		if (!guard) return;
		setPasswordBusy(false);
		m_passwordHint->setText(result.ok ? QStringLiteral("验证码已发送至绑定邮箱，请查收")
										  : QStringLiteral("发送失败：") + result.error);
	});
}

void AccountDialog::doChangePassword() {
	const QString code = m_passwordCode->text().trimmed();
	const QString password = m_newPassword->text();
	if (code.isEmpty()) {
		m_passwordHint->setText(QStringLiteral("请先填写验证码"));
		return;
	}
	if (password.length() < 8 || password.length() > 128) {
		m_passwordHint->setText(QStringLiteral("新密码长度需在 8-128 位之间"));
		return;
	}
	if (password != m_confirmPassword->text()) {
		m_passwordHint->setText(QStringLiteral("两次输入的新密码不一致"));
		return;
	}

	m_passwordHint->setText(QStringLiteral("正在修改密码…"));
	setPasswordBusy(true);
	QPointer<AccountDialog> guard(this);
	m_api->changePassword(code, password, [this, guard](const ApiClient::Result &result) {
		if (!guard) return;
		setPasswordBusy(false);
		if (!result.ok) {
			m_passwordHint->setText(QStringLiteral("修改失败：") + result.error);
			return;
		}
		m_passwordCode->clear();
		m_newPassword->clear();
		m_confirmPassword->clear();
		m_passwordHint->setText(QStringLiteral("密码已修改，当前登录保持有效"));
	});
}

void AccountDialog::setEmailBusy(bool busy) {
	m_sendEmailCode->setEnabled(!busy);
	m_changeEmailButton->setEnabled(!busy);
}

void AccountDialog::sendEmailCode() {
	const QString password = m_emailPassword->text();
	const QString email = m_newEmail->text().trimmed();
	if (password.isEmpty()) {
		m_emailHint->setText(QStringLiteral("请先填写登录密码"));
		return;
	}
	if (!email.contains(QLatin1Char('@')) || !email.contains(QLatin1Char('.'))) {
		m_emailHint->setText(QStringLiteral("请输入有效的邮箱地址"));
		return;
	}

	m_emailHint->setText(QStringLiteral("正在发送验证码…"));
	setEmailBusy(true);
	QPointer<AccountDialog> guard(this);
	m_api->sendChangeEmailCode(password, email, [this, guard](const ApiClient::Result &result) {
		if (!guard) return;
		setEmailBusy(false);
		m_emailHint->setText(result.ok ? QStringLiteral("验证码已发送至新邮箱，请查收")
									   : QStringLiteral("发送失败：") + result.error);
	});
}

void AccountDialog::doChangeEmail() {
	const QString password = m_emailPassword->text();
	const QString email = m_newEmail->text().trimmed();
	const QString code = m_emailCode->text().trimmed();
	if (password.isEmpty() || email.isEmpty() || code.isEmpty()) {
		m_emailHint->setText(QStringLiteral("请填写登录密码、新邮箱与验证码"));
		return;
	}

	m_emailHint->setText(QStringLiteral("正在换绑邮箱…"));
	setEmailBusy(true);
	QPointer<AccountDialog> guard(this);
	m_api->changeEmail(password, email, code, [this, guard](const ApiClient::Result &result) {
		if (!guard) return;
		setEmailBusy(false);
		if (!result.ok) {
			m_emailHint->setText(QStringLiteral("换绑失败：") + result.error);
			return;
		}
		m_emailPassword->clear();
		m_newEmail->clear();
		m_emailCode->clear();
		m_emailHint->setText(QStringLiteral("邮箱已更新"));
		loadMe();
	});
}
