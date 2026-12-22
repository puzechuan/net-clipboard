#pragma once

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QUrlQuery>
#include <functional>

// 与 Worker 端 /api/* 契约对应的异步 HTTP 客户端。
// 所有请求带 X-Client: app，登录后用 Authorization: Bearer <token>。
class ApiClient : public QObject {
	Q_OBJECT
public:
	struct Result {
		bool ok = false;
		int status = 0;
		bool unauthorized = false;
		QJsonObject data;
		QString error;
	};
	using Callback = std::function<void(const Result &)>;

	explicit ApiClient(QObject *parent = nullptr);

	void setServer(const QString &value);
	void setToken(const QString &value);
	QString server() const { return m_server; }
	QString token() const { return m_token; }

	void getConfig(Callback cb);
	void login(const QString &username, const QString &password, const QString &device, Callback cb);
	void registerAccount(const QString &username, const QString &email, const QString &code,
						 const QString &password, const QString &device, Callback cb);
	void sendEmailCode(const QString &email, const QString &purpose, Callback cb);
	void resetPassword(const QString &email, const QString &code, const QString &password, Callback cb);
	void logout(Callback cb);
	void getMe(Callback cb);

	void getDevices(Callback cb);
	void getLatest(qint64 after, Callback cb);
	void getHistory(int limit, qint64 before, const QString &device, Callback cb);
	void pushClip(const QString &content, const QString &device, const QString &clientId, Callback cb);
	// id > 0 删除单条；device 非空清空该设备；两者皆空清空全部
	void deleteClip(qint64 id, const QString &device, Callback cb);

signals:
	void sessionExpired();

private:
	void request(const QString &method, const QString &path, const QUrlQuery &query,
				 const QByteArray &body, Callback cb);

	QNetworkAccessManager m_nam;
	QString m_server;
	QString m_token;
};
