#pragma once

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QUrlQuery>
#include <functional>

// 与 Worker 端 /api/* 契约对应的异步 HTTP 客户端。
// 所有请求带 X-Client: desktop，登录后用 Authorization: Bearer <token>。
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
	// deviceId 为本机 UUID 设备 ID，服务端据此登记并校验是否与其他账号重复
	void registerDevice(const QString &deviceId, const QString &device, Callback cb);
	void login(const QString &username, const QString &password, const QString &device,
			   const QString &deviceId, Callback cb);
	void registerAccount(const QString &username, const QString &email, const QString &code,
						 const QString &password, const QString &device, const QString &deviceId,
						 Callback cb);
	void sendEmailCode(const QString &email, const QString &purpose, Callback cb);
	void resetPassword(const QString &email, const QString &code, const QString &password, Callback cb);
	void sendChangePasswordCode(Callback cb);
	void changePassword(const QString &code, const QString &newPassword, Callback cb);
	void sendChangeEmailCode(const QString &password, const QString &email, Callback cb);
	void changeEmail(const QString &password, const QString &email, const QString &code, Callback cb);
	void logout(Callback cb);
	// 登录状态心跳：上报后服务端刷新最近登录时间并顺延会话有效期
	void heartbeat(Callback cb);
	void getMe(Callback cb);

	void getDevices(Callback cb);
	// 已登录设备会话（管理端接口），page 从 1 开始
	void getSessions(int page, int pageSize, Callback cb);
	// 移除指定会话 / 移除除当前会话外的全部会话；响应含 deleted 与 clipboard_deleted
	void revokeSession(const QString &sessionId, Callback cb);
	void revokeOtherSessions(Callback cb);
	void getLatest(qint64 after, Callback cb);
	// 历史/清空优先按 deviceId 精确筛选；为空时回退按设备名
	void getHistory(int limit, qint64 before, const QString &device, const QString &deviceId,
					const QString &q, Callback cb);
	void pushClip(const QString &content, const QString &device, const QString &deviceId,
				  const QString &clientId, Callback cb);
	// id > 0 删除单条；deviceId/device 非空清空对应设备；均空清空全部
	void deleteClip(qint64 id, const QString &device, const QString &deviceId, Callback cb);

signals:
	void sessionExpired();

private:
	void request(const QString &method, const QString &path, const QUrlQuery &query,
				 const QByteArray &body, Callback cb);

	QNetworkAccessManager m_nam;
	QString m_server;
	QString m_token;
};
