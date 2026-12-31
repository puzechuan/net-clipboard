#pragma once

#include <QDialog>
#include <QString>

class ApiClient;
class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;

class SettingsDialog : public QDialog {
	Q_OBJECT
public:
	explicit SettingsDialog(ApiClient *api, QWidget *parent = nullptr);
	bool serverChanged() const { return m_serverChanged; }

signals:
	void settingsChanged();

protected:
	void accept() override;

private:
	void commitSettings(const QString &server, bool changed);

	ApiClient *m_api;
	QLineEdit *m_server = nullptr;
	QLineEdit *m_device = nullptr;
	QCheckBox *m_upload = nullptr;
	QCheckBox *m_download = nullptr;
	QCheckBox *m_minimize = nullptr;
	QCheckBox *m_autoStart = nullptr;
	QSpinBox *m_poll = nullptr;
	QLabel *m_error = nullptr;
	QPushButton *m_saveButton = nullptr;
	bool m_serverChanged = false;
	bool m_checking = false;
};
