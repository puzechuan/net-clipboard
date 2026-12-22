#pragma once

#include <QDialog>

class ApiClient;
class QCheckBox;
class QGroupBox;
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
	void sendPasswordCode();
	void doChangePassword();
	void setAccountBusy(bool busy);

	ApiClient *m_api;
	QLabel *m_accountHint = nullptr;
	QLineEdit *m_passwordCode = nullptr;
	QLineEdit *m_newPassword = nullptr;
	QLineEdit *m_confirmPassword = nullptr;
	QPushButton *m_sendCodeButton = nullptr;
	QPushButton *m_changePasswordButton = nullptr;

	QLineEdit *m_server = nullptr;
	QLineEdit *m_device = nullptr;
	QCheckBox *m_upload = nullptr;
	QCheckBox *m_download = nullptr;
	QCheckBox *m_minimize = nullptr;
	QCheckBox *m_autoStart = nullptr;
	QSpinBox *m_poll = nullptr;
	bool m_serverChanged = false;
};
