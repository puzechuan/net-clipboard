#pragma once

#include <QDialog>

class ApiClient;
class QCheckBox;
class QLineEdit;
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
	ApiClient *m_api;
	QLineEdit *m_server = nullptr;
	QLineEdit *m_device = nullptr;
	QCheckBox *m_upload = nullptr;
	QCheckBox *m_download = nullptr;
	QCheckBox *m_minimize = nullptr;
	QCheckBox *m_autoStart = nullptr;
	QSpinBox *m_poll = nullptr;
	bool m_serverChanged = false;
};
