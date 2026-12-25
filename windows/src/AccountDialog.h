#pragma once

#include <QDialog>

class ApiClient;
class QLabel;
class QLineEdit;
class QPushButton;

// 账号中心：显示当前登录用户，提供修改密码、绑定/换绑邮箱与退出登录
class AccountDialog : public QDialog {
	Q_OBJECT
public:
	explicit AccountDialog(ApiClient *api, QWidget *parent = nullptr);

signals:
	void logoutRequested();

private:
	void loadMe();
	void sendPasswordCode();
	void doChangePassword();
	void sendEmailCode();
	void doChangeEmail();
	void setPasswordBusy(bool busy);
	void setEmailBusy(bool busy);

	ApiClient *m_api = nullptr;
	QLabel *m_usernameLabel = nullptr;
	QLabel *m_metaLabel = nullptr;
	QLabel *m_passwordHint = nullptr;
	QLabel *m_emailHint = nullptr;
	QLineEdit *m_passwordCode = nullptr;
	QLineEdit *m_newPassword = nullptr;
	QLineEdit *m_confirmPassword = nullptr;
	QLineEdit *m_emailPassword = nullptr;
	QLineEdit *m_newEmail = nullptr;
	QLineEdit *m_emailCode = nullptr;
	QPushButton *m_sendPasswordCode = nullptr;
	QPushButton *m_changePasswordButton = nullptr;
	QPushButton *m_sendEmailCode = nullptr;
	QPushButton *m_changeEmailButton = nullptr;
};
