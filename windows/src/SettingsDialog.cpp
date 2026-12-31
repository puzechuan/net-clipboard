#include "SettingsDialog.h"

#include "ApiClient.h"
#include "AppSettings.h"

#include <QCheckBox>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPolygon>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace {

// 与主页面一致的黑白圆角勾选框
class StyleCheckBox : public QCheckBox {
public:
	using QCheckBox::QCheckBox;

protected:
	void paintEvent(QPaintEvent *) override {
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing, true);
		const int box = 18;
		const int y = (height() - box) / 2;
		const QColor fill = isChecked() ? QColor(QStringLiteral("#111111"))
									   : QColor(QStringLiteral("#ffffff"));
		const QColor border = isChecked() ? QColor(QStringLiteral("#111111"))
										 : QColor(underMouse() ? QStringLiteral("#bdbdbd")
															  : QStringLiteral("#d5d5d5"));
		painter.setPen(QPen(border, 1));
		painter.setBrush(fill);
		painter.drawRoundedRect(0, y, box, box, 5, 5);
		if (isChecked()) {
			painter.setPen(QPen(Qt::white, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
			painter.drawPolyline(QPolygon() << QPoint(4, y + 9)
											<< QPoint(8, y + 13)
											<< QPoint(14, y + 5));
		}
		painter.setPen(QColor(QStringLiteral("#0b0b0b")));
		painter.setFont(font());
		painter.drawText(QRect(box + 9, 0, width() - box - 9, height()),
						 Qt::AlignVCenter | Qt::AlignLeft, text());
	}
};

}  // namespace

SettingsDialog::SettingsDialog(ApiClient *api, QWidget *parent)
	: QDialog(parent), m_api(api) {
	setObjectName(QStringLiteral("settingsDialogRoot"));
	setWindowTitle(QStringLiteral("设置"));
	setWindowIcon(QIcon(QStringLiteral(":/icon.png")));
	setMinimumWidth(520);
	setStyleSheet(QString::fromUtf8(R"(
#settingsDialogRoot { background: #ffffff; }
#setLabel { font-size: 13px; font-weight: 600; color: #0b0b0b; }
#setInput, #setSpin { background: #fafafa; border: 1px solid #e3e3e3; border-radius: 10px; padding: 7px 12px; font-size: 13px; color: #0b0b0b; }
#setInput:focus, #setSpin:focus { border-color: #bdbdbd; background: #ffffff; outline: none; }
#setSpin::up-button, #setSpin::down-button { width: 20px; }
#setOptionsCard { background: #fafafa; border: 1px solid #e8e8e8; border-radius: 14px; }
#setNote { font-size: 12px; color: #757575; }
#setError { font-size: 12px; font-weight: 600; color: #d93025; }
#setPillPrimary { background: #111111; color: #ffffff; border: none; border-radius: 15px; padding: 7px 20px; font-size: 13px; font-weight: 600; }
#setPillPrimary:hover { background: #000000; }
#setPillGhost { background: #ffffff; color: #0b0b0b; border: 1px solid #e3e3e3; border-radius: 15px; padding: 6px 18px; font-size: 13px; font-weight: 600; }
#setPillGhost:hover { background: #f6f6f6; }
)"));

	const auto &settings = AppSettings::instance();

	auto *root = new QVBoxLayout(this);
	root->setContentsMargins(24, 20, 24, 18);
	root->setSpacing(14);

	auto *form = new QFormLayout();
	form->setLabelAlignment(Qt::AlignLeft);
	form->setFormAlignment(Qt::AlignLeft);
	form->setHorizontalSpacing(16);
	form->setVerticalSpacing(12);

	auto makeLabel = [this](const QString &text) {
		auto *label = new QLabel(text, this);
		label->setObjectName(QStringLiteral("setLabel"));
		return label;
	};

	m_server = new QLineEdit(settings.server(), this);
	m_server->setObjectName(QStringLiteral("setInput"));
	m_device = new QLineEdit(settings.deviceName(), this);
	m_device->setObjectName(QStringLiteral("setInput"));
	m_poll = new QSpinBox(this);
	m_poll->setObjectName(QStringLiteral("setSpin"));
	m_poll->setRange(1, 300);
	m_poll->setSuffix(QStringLiteral(" 秒"));
	m_poll->setValue(settings.pollSeconds());

	form->addRow(makeLabel(QStringLiteral("服务器地址")), m_server);
	form->addRow(makeLabel(QStringLiteral("设备名称")), m_device);
	form->addRow(makeLabel(QStringLiteral("同步间隔")), m_poll);
	root->addLayout(form);

	auto *optionsCard = new QFrame(this);
	optionsCard->setObjectName(QStringLiteral("setOptionsCard"));
	auto *optionsLayout = new QVBoxLayout(optionsCard);
	optionsLayout->setContentsMargins(18, 14, 18, 14);
	optionsLayout->setSpacing(12);

	m_upload = new StyleCheckBox(QStringLiteral("本机剪贴板变化时自动上传"), optionsCard);
	m_upload->setChecked(settings.autoUpload());
	m_download = new StyleCheckBox(QStringLiteral("收到远端新内容时自动写入本机剪贴板"), optionsCard);
	m_download->setChecked(settings.autoDownload());
	m_minimize = new StyleCheckBox(QStringLiteral("关闭窗口时最小化到托盘"), optionsCard);
	m_minimize->setChecked(settings.minimizeToTray());
	m_autoStart = new StyleCheckBox(QStringLiteral("开机自动启动"), optionsCard);
	m_autoStart->setChecked(settings.autoStart());

	optionsLayout->addWidget(m_upload);
	optionsLayout->addWidget(m_download);
	optionsLayout->addWidget(m_minimize);
	optionsLayout->addWidget(m_autoStart);
	root->addWidget(optionsCard);

	auto *note = new QLabel(QStringLiteral("修改服务器地址后需要重新登录；设备名称对下次推送生效。"), this);
	note->setObjectName(QStringLiteral("setNote"));
	note->setWordWrap(true);
	root->addWidget(note);

	m_error = new QLabel(this);
	m_error->setObjectName(QStringLiteral("setError"));
	m_error->setWordWrap(true);
	m_error->hide();
	root->addWidget(m_error);

	auto *buttons = new QHBoxLayout();
	buttons->setSpacing(10);
	auto *cancelButton = new QPushButton(QStringLiteral("取消"), this);
	cancelButton->setObjectName(QStringLiteral("setPillGhost"));
	m_saveButton = new QPushButton(QStringLiteral("保存"), this);
	m_saveButton->setObjectName(QStringLiteral("setPillPrimary"));
	buttons->addStretch(1);
	buttons->addWidget(cancelButton);
	buttons->addWidget(m_saveButton);
	root->addLayout(buttons);

	connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);
	connect(m_saveButton, &QPushButton::clicked, this, &SettingsDialog::accept);
}

void SettingsDialog::accept() {
	if (m_checking) return;
	auto &settings = AppSettings::instance();
	QString server = m_server->text().trimmed();
	while (server.endsWith(QLatin1Char('/')) && server.size() > 1) server.chop(1);
	const bool changed = server != settings.server();
	// 修改了服务器地址：先探测新地址是否可访问，不可访问时提示并停留在设置弹窗
	if (changed && !server.isEmpty() && m_api) {
		m_checking = true;
		if (m_saveButton) m_saveButton->setEnabled(false);
		m_error->setText(QStringLiteral("正在检测服务器…"));
		m_error->show();
		const QString oldServer = m_api->server();
		const QString oldToken = m_api->token();
		m_api->setServer(server);
		m_api->setToken(QString());
		m_api->getConfig([this, server, changed, oldServer, oldToken](const ApiClient::Result &result) {
			m_checking = false;
			if (m_saveButton) m_saveButton->setEnabled(true);
			m_api->setServer(oldServer);
			m_api->setToken(oldToken);
			if (result.status == 0) {
				m_error->setText(QStringLiteral("服务器地址无法访问"));
				return;
			}
			if (!result.ok) {
				m_error->setText(QStringLiteral("服务器无法使用：") + result.error);
				return;
			}
			m_error->hide();
			commitSettings(server, changed);
		});
		return;
	}
	commitSettings(server, changed);
}

void SettingsDialog::commitSettings(const QString &server, bool changed) {
	auto &settings = AppSettings::instance();
	m_serverChanged = changed;
	settings.setServer(server);
	const QString previousDeviceName = settings.deviceName();
	const QString nextDeviceName = m_device->text().trimmed().isEmpty()
								   ? AppSettings::defaultDeviceName()
								   : m_device->text().trimmed();
	settings.setDeviceName(nextDeviceName);
	// 设备改名后同步给服务端登记，设备列表与后续上传展示新名称
	if (m_api && nextDeviceName != previousDeviceName) {
		m_api->registerDevice(settings.deviceId(), nextDeviceName,
							  [](const ApiClient::Result &) {});
	}
	settings.setPollSeconds(m_poll->value());
	settings.setAutoUpload(m_upload->isChecked());
	settings.setAutoDownload(m_download->isChecked());
	settings.setMinimizeToTray(m_minimize->isChecked());
	settings.setAutoStart(m_autoStart->isChecked());
	emit settingsChanged();
	QDialog::accept();
}
