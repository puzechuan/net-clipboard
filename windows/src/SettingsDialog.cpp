#include "SettingsDialog.h"

#include "ApiClient.h"
#include "AppSettings.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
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

	auto *note = new QLabel(QStringLiteral("修改服务器地址后需要重新登录；设备名称对下次推送生效。"), this);
	note->setWordWrap(true);
	root->addWidget(note);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	root->addWidget(buttons);
	connect(buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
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
