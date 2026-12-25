#include "AccountDialog.h"

#include "ApiClient.h"
#include "AppDialog.h"
#include "AppSettings.h"

#include <QDateTime>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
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

QLabel *fieldLabel(const QString &text, QWidget *parent) {
	auto *label = new QLabel(text, parent);
	label->setObjectName(QStringLiteral("accFieldLabel"));
	return label;
}

QFrame *makeCard(QWidget *parent, const QString &title, QVBoxLayout **body) {
	auto *card = new QFrame(parent);
	card->setObjectName(QStringLiteral("accCard"));
	auto *layout = new QVBoxLayout(card);
	layout->setContentsMargins(18, 14, 18, 14);
	layout->setSpacing(10);
	auto *titleLabel = new QLabel(title, card);
	titleLabel->setObjectName(QStringLiteral("accCardTitle"));
	layout->addWidget(titleLabel);
	*body = layout;
	return card;
}

QFormLayout *makeForm() {
	auto *form = new QFormLayout();
	form->setContentsMargins(0, 0, 0, 0);
	form->setHorizontalSpacing(14);
	form->setVerticalSpacing(10);
	form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
	form->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
	return form;
}
}  // namespace

AccountDialog::AccountDialog(ApiClient *api, QWidget *parent)
	: QDialog(parent), m_api(api) {
	setObjectName(QStringLiteral("accountDialogRoot"));
	setWindowTitle(QStringLiteral("账号"));
	setWindowIcon(QIcon(QStringLiteral(":/icon.png")));
	setMinimumWidth(520);
	setStyleSheet(QString::fromUtf8(R"(
#accountDialogRoot { background: #ffffff; }
#accIdentityCard, #accCard { background: #fafafa; border: 1px solid #e8e8e8; border-radius: 14px; }
#accUsername { font-size: 18px; font-weight: 700; color: #0b0b0b; }
#accMeta { font-size: 12px; color: #757575; }
#accCardTitle { font-size: 13px; font-weight: 700; color: #0b0b0b; }
#accFieldLabel { font-size: 12px; color: #757575; }
#accInput { background: #ffffff; border: 1px solid #e3e3e3; border-radius: 10px; padding: 7px 12px; font-size: 13px; color: #0b0b0b; }
#accInput:focus { border-color: #bdbdbd; outline: none; }
#accHint { font-size: 12px; color: #757575; }
#accPillPrimary { background: #111111; color: #ffffff; border: none; border-radius: 15px; padding: 7px 18px; font-size: 13px; font-weight: 600; }
#accPillPrimary:hover:enabled { background: #000000; }
#accPillPrimary:disabled { background: #d9d9d9; color: #ffffff; }
#accPillGhost { background: #ffffff; color: #0b0b0b; border: 1px solid #e3e3e3; border-radius: 13px; padding: 7px 14px; font-size: 12px; font-weight: 600; }
#accPillGhost:hover:enabled { background: #f6f6f6; }
#accPillGhost:disabled { color: #b5b5b5; }
#accLogoutBtn { background: #ffffff; color: #dd3333; border: 1px solid #f0c9c9; border-radius: 15px; padding: 7px 16px; font-size: 12px; font-weight: 600; }
#accLogoutBtn:hover { background: #fdeeee; }
#accCloseBtn { background: #ffffff; color: #0b0b0b; border: 1px solid #e3e3e3; border-radius: 15px; padding: 7px 20px; font-size: 13px; font-weight: 600; }
#accCloseBtn:hover { background: #f6f6f6; }
)"));

	auto *root = new QVBoxLayout(this);
	root->setContentsMargins(24, 20, 24, 18);
	root->setSpacing(14);

	// 当前登录身份：左侧账号信息，右侧退出登录
	auto *identity = new QFrame(this);
	identity->setObjectName(QStringLiteral("accIdentityCard"));
	auto *identityLayout = new QHBoxLayout(identity);
	identityLayout->setContentsMargins(18, 14, 18, 14);
	identityLayout->setSpacing(12);
	auto *infoLayout = new QVBoxLayout();
	infoLayout->setSpacing(4);
	m_usernameLabel = new QLabel(AppSettings::instance().username(), identity);
	m_usernameLabel->setObjectName(QStringLiteral("accUsername"));
	m_metaLabel = new QLabel(QStringLiteral("正在加载账号信息…"), identity);
	m_metaLabel->setObjectName(QStringLiteral("accMeta"));
	m_metaLabel->setWordWrap(true);
	infoLayout->addWidget(m_usernameLabel);
	infoLayout->addWidget(m_metaLabel);
	identityLayout->addLayout(infoLayout, 1);
	auto *logoutButton = new QPushButton(QStringLiteral("退出登录"), identity);
	logoutButton->setObjectName(QStringLiteral("accLogoutBtn"));
	logoutButton->setCursor(Qt::PointingHandCursor);
	identityLayout->addWidget(logoutButton, 0, Qt::AlignVCenter);
	root->addWidget(identity);

	// 修改密码：验证码发到绑定邮箱，成功后当前会话保持登录
	QVBoxLayout *passwordBody = nullptr;
	auto *passwordCard = makeCard(this, QStringLiteral("修改密码"), &passwordBody);
	auto *passwordForm = makeForm();
	m_passwordCode = new QLineEdit(passwordCard);
	m_passwordCode->setObjectName(QStringLiteral("accInput"));
	m_passwordCode->setPlaceholderText(QStringLiteral("绑定邮箱收到的 6 位验证码"));
	m_sendPasswordCode = new QPushButton(QStringLiteral("发送验证码"), passwordCard);
	m_sendPasswordCode->setObjectName(QStringLiteral("accPillGhost"));
	m_sendPasswordCode->setCursor(Qt::PointingHandCursor);
	auto *passwordCodeRow = new QHBoxLayout();
	passwordCodeRow->setSpacing(8);
	passwordCodeRow->addWidget(m_passwordCode, 1);
	passwordCodeRow->addWidget(m_sendPasswordCode);
	m_newPassword = new QLineEdit(passwordCard);
	m_newPassword->setObjectName(QStringLiteral("accInput"));
	m_newPassword->setEchoMode(QLineEdit::Password);
	m_newPassword->setPlaceholderText(QStringLiteral("新密码（8-128 位）"));
	m_confirmPassword = new QLineEdit(passwordCard);
	m_confirmPassword->setObjectName(QStringLiteral("accInput"));
	m_confirmPassword->setEchoMode(QLineEdit::Password);
	m_confirmPassword->setPlaceholderText(QStringLiteral("再次输入新密码"));
	m_changePasswordButton = new QPushButton(QStringLiteral("确认修改"), passwordCard);
	m_changePasswordButton->setObjectName(QStringLiteral("accPillPrimary"));
	m_changePasswordButton->setCursor(Qt::PointingHandCursor);
	m_passwordHint = new QLabel(QStringLiteral("验证码将发送到绑定邮箱，修改密码仅影响登录密码，当前登录保持有效。"), passwordCard);
	m_passwordHint->setObjectName(QStringLiteral("accHint"));
	m_passwordHint->setWordWrap(true);
	passwordForm->addRow(fieldLabel(QStringLiteral("验证码"), passwordCard), passwordCodeRow);
	passwordForm->addRow(fieldLabel(QStringLiteral("新密码"), passwordCard), m_newPassword);
	passwordForm->addRow(fieldLabel(QStringLiteral("确认密码"), passwordCard), m_confirmPassword);
	passwordBody->addLayout(passwordForm);
	passwordBody->addWidget(m_changePasswordButton, 0, Qt::AlignLeft);
	passwordBody->addWidget(m_passwordHint);
	root->addWidget(passwordCard);

	// 绑定 / 换绑邮箱：验证登录密码后向新邮箱发验证码
	QVBoxLayout *emailBody = nullptr;
	auto *emailCard = makeCard(this, QStringLiteral("绑定 / 换绑邮箱"), &emailBody);
	auto *emailForm = makeForm();
	m_emailPassword = new QLineEdit(emailCard);
	m_emailPassword->setObjectName(QStringLiteral("accInput"));
	m_emailPassword->setEchoMode(QLineEdit::Password);
	m_emailPassword->setPlaceholderText(QStringLiteral("当前登录密码"));
	m_newEmail = new QLineEdit(emailCard);
	m_newEmail->setObjectName(QStringLiteral("accInput"));
	m_newEmail->setPlaceholderText(QStringLiteral("新邮箱地址"));
	m_emailCode = new QLineEdit(emailCard);
	m_emailCode->setObjectName(QStringLiteral("accInput"));
	m_emailCode->setPlaceholderText(QStringLiteral("新邮箱收到的 6 位验证码"));
	m_sendEmailCode = new QPushButton(QStringLiteral("发送验证码"), emailCard);
	m_sendEmailCode->setObjectName(QStringLiteral("accPillGhost"));
	m_sendEmailCode->setCursor(Qt::PointingHandCursor);
	auto *emailCodeRow = new QHBoxLayout();
	emailCodeRow->setSpacing(8);
	emailCodeRow->addWidget(m_emailCode, 1);
	emailCodeRow->addWidget(m_sendEmailCode);
	m_changeEmailButton = new QPushButton(QStringLiteral("确认换绑"), emailCard);
	m_changeEmailButton->setObjectName(QStringLiteral("accPillPrimary"));
	m_changeEmailButton->setCursor(Qt::PointingHandCursor);
	m_emailHint = new QLabel(QStringLiteral("未绑定邮箱或原邮箱已弃用时，验证登录密码后可绑定新邮箱，验证码将发送到新邮箱。"), emailCard);
	m_emailHint->setObjectName(QStringLiteral("accHint"));
	m_emailHint->setWordWrap(true);
	emailForm->addRow(fieldLabel(QStringLiteral("登录密码"), emailCard), m_emailPassword);
	emailForm->addRow(fieldLabel(QStringLiteral("新邮箱"), emailCard), m_newEmail);
	emailForm->addRow(fieldLabel(QStringLiteral("验证码"), emailCard), emailCodeRow);
	emailBody->addLayout(emailForm);
	emailBody->addWidget(m_changeEmailButton, 0, Qt::AlignLeft);
	emailBody->addWidget(m_emailHint);
	root->addWidget(emailCard);

	// 底部操作：关闭
	auto *foot = new QHBoxLayout();
	auto *closeButton = new QPushButton(QStringLiteral("关闭"), this);
	closeButton->setObjectName(QStringLiteral("accCloseBtn"));
	closeButton->setCursor(Qt::PointingHandCursor);
	foot->addStretch(1);
	foot->addWidget(closeButton);
	root->addLayout(foot);

	connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
	connect(logoutButton, &QPushButton::clicked, this, [this] {
		if (!AppDialog::confirm(this, QStringLiteral("退出登录"),
								QStringLiteral("确定退出当前账号吗？退出后需要重新登录才能同步剪贴板。"),
								QStringLiteral("退出登录"), true))
			return;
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
