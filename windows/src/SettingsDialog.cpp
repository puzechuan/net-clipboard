#include "SettingsDialog.h"

#include "ApiClient.h"
#include "AppSettings.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

SettingsDialog::SettingsDialog(ApiClient *api, QWidget *parent)
	: QDialog(parent), m_api(api) {
	setWindowTitle(QStringLiteral("设置"));
	setMinimumWidth(460);
	const auto &settings = AppSettings::instance();

	auto *root = new QVBoxLayout(this);
	auto *form = new QFormLayout();

	m_server = new QLineEdit(settings.server(), this);
	m_device = new QLineEdit(settings.deviceName(), this);
	m_poll = new QSpinBox(this);
	m_poll->setRange(1, 300);
	m_poll->setSuffix(QStringLiteral(" 秒"));
	m_poll->setValue(settings.pollSeconds());
	m_upload = new QCheckBox(QStringLiteral("本机剪贴板变化时自动上传"), this);
	m_upload->setChecked(settings.autoUpload());
	m_download = new QCheckBox(QStringLiteral("收到远端新内容时自动写入本机剪贴板"), this);
	m_download->setChecked(settings.autoDownload());
	m_minimize = new QCheckBox(QStringLiteral("关闭窗口时最小化到托盘"), this);
	m_minimize->setChecked(settings.minimizeToTray());
	m_autoStart = new QCheckBox(QStringLiteral("开机自动启动"), this);
	m_autoStart->setChecked(settings.autoStart());

	form->addRow(QStringLiteral("服务器地址"), m_server);
	form->addRow(QStringLiteral("设备名称"), m_device);
	form->addRow(QStringLiteral("同步间隔"), m_poll);
	root->addLayout(form);
	root->addWidget(m_upload);
	root->addWidget(m_download);
	root->addWidget(m_minimize);
	root->addWidget(m_autoStart);

	// 账号安全：修改密码走 /api/me/password/code + /api/me/password，
	// 成功后当前会话保持登录（与后端语义一致）。
	auto *account = new QGroupBox(QStringLiteral("账号安全 · 修改密码"), this);
	auto *accountForm = new QFormLayout(account);
	m_passwordCode = new QLineEdit(account);
	m_passwordCode->setPlaceholderText(QStringLiteral("绑定邮箱收到的验证码"));
	m_sendCodeButton = new QPushButton(QStringLiteral("发送验证码"), account);
	auto *codeRow = new QHBoxLayout();
	codeRow->addWidget(m_passwordCode, 1);
	codeRow->addWidget(m_sendCodeButton);
	m_newPassword = new QLineEdit(account);
	m_newPassword->setEchoMode(QLineEdit::Password);
	m_newPassword->setPlaceholderText(QStringLiteral("8-128 位"));
	m_confirmPassword = new QLineEdit(account);
	m_confirmPassword->setEchoMode(QLineEdit::Password);
	m_confirmPassword->setPlaceholderText(QStringLiteral("再次输入新密码"));
	accountForm->addRow(QStringLiteral("验证码"), codeRow);
	accountForm->addRow(QStringLiteral("新密码"), m_newPassword);
	accountForm->addRow(QStringLiteral("确认密码"), m_confirmPassword);
	m_changePasswordButton = new QPushButton(QStringLiteral("确认修改"), account);
	m_accountHint = new QLabel(QStringLiteral("修改密码仅影响登录密码，当前登录保持有效。"), account);
	m_accountHint->setWordWrap(true);
	accountForm->addRow(m_changePasswordButton);
	accountForm->addRow(m_accountHint);
	root->addWidget(account);

	connect(m_sendCodeButton, &QPushButton::clicked, this, &SettingsDialog::sendPasswordCode);
	connect(m_changePasswordButton, &QPushButton::clicked, this, &SettingsDialog::doChangePassword);

	auto *note = new QLabel(QStringLiteral("修改服务器地址后需要重新登录；设备名称对下次推送生效。"), this);
	note->setWordWrap(true);
	root->addWidget(note);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	root->addWidget(buttons);
	connect(buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

void SettingsDialog::setAccountBusy(bool busy) {
	m_sendCodeButton->setEnabled(!busy);
	m_changePasswordButton->setEnabled(!busy);
}

void SettingsDialog::sendPasswordCode() {
	m_accountHint->setText(QStringLiteral("正在发送验证码…"));
	setAccountBusy(true);
	QPointer<SettingsDialog> guard(this);
	m_api->sendChangePasswordCode([this, guard](const ApiClient::Result &result) {
		if (!guard) return;
		setAccountBusy(false);
		m_accountHint->setText(result.ok ? QStringLiteral("验证码已发送至绑定邮箱，请查收")
										 : QStringLiteral("发送失败：") + result.error);
	});
}

void SettingsDialog::doChangePassword() {
	const QString code = m_passwordCode->text().trimmed();
	const QString password = m_newPassword->text();
	if (code.isEmpty()) {
		m_accountHint->setText(QStringLiteral("请先填写验证码"));
		return;
	}
	if (password.length() < 8 || password.length() > 128) {
		m_accountHint->setText(QStringLiteral("新密码长度需在 8-128 位之间"));
		return;
	}
	if (password != m_confirmPassword->text()) {
		m_accountHint->setText(QStringLiteral("两次输入的新密码不一致"));
		return;
	}

	m_accountHint->setText(QStringLiteral("正在修改密码…"));
	setAccountBusy(true);
	QPointer<SettingsDialog> guard(this);
	m_api->changePassword(code, password, [this, guard](const ApiClient::Result &result) {
		if (!guard) return;
		setAccountBusy(false);
		if (!result.ok) {
			m_accountHint->setText(QStringLiteral("修改失败：") + result.error);
			return;
		}
		m_passwordCode->clear();
		m_newPassword->clear();
		m_confirmPassword->clear();
		m_accountHint->setText(QStringLiteral("密码已修改，当前登录保持有效"));
	});
}

void SettingsDialog::accept() {
	auto &settings = AppSettings::instance();
	QString server = m_server->text().trimmed();
	while (server.endsWith(QLatin1Char('/')) && server.size() > 1) server.chop(1);
	m_serverChanged = server != settings.server();
	settings.setServer(server);
	settings.setDeviceName(m_device->text().trimmed().isEmpty()
							   ? AppSettings::defaultDeviceName()
							   : m_device->text().trimmed());
	settings.setPollSeconds(m_poll->value());
	settings.setAutoUpload(m_upload->isChecked());
	settings.setAutoDownload(m_download->isChecked());
	settings.setMinimizeToTray(m_minimize->isChecked());
	settings.setAutoStart(m_autoStart->isChecked());
	emit settingsChanged();
	QDialog::accept();
}
