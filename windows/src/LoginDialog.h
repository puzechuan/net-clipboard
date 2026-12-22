#pragma once

#include <QDialog>
#include <QJsonObject>

class ApiClient;
class QLabel;
class QLineEdit;
class QPushButton;
class QTabWidget;

// 登录 / 注册 / 找回密码，共用服务器地址与设备名
class LoginDialog : public QDialog {
	Q_OBJECT
public:
	explicit LoginDialog(ApiClient *api, QWidget *parent = nullptr);

private:
	void setupUi();
	QWidget *buildLoginTab();
	QWidget *buildRegisterTab();
	QWidget *buildResetTab();

	void testServer();
	void doLogin();
	void sendRegisterCode();
	void doRegister();
	void sendResetCode();
	void doResetPassword();
	void setBusy(bool busy, const QString &hint);
	void saveSession(const QJsonObject &data);
	void applyConfig(const QJsonObject &config);

	ApiClient *m_api;
	QLineEdit *m_server = nullptr;
	QLineEdit *m_device = nullptr;
	QLineEdit *m_loginUser = nullptr;
	QLineEdit *m_loginPassword = nullptr;
	QLineEdit *m_regUser = nullptr;
	QLineEdit *m_regEmail = nullptr;
	QLineEdit *m_regCode = nullptr;
	QLineEdit *m_regPassword = nullptr;
	QLineEdit *m_resetEmail = nullptr;
	QLineEdit *m_resetCode = nullptr;
	QLineEdit *m_resetPassword = nullptr;
	QTabWidget *m_tabs = nullptr;
	QLabel *m_hint = nullptr;
	QPushButton *m_loginButton = nullptr;
	QPushButton *m_registerButton = nullptr;
	QPushButton *m_resetButton = nullptr;
	bool m_busy = false;
};
