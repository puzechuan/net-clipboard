#include "ApiClient.h"

#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>

#include <initializer_list>
#include <utility>
#include <vector>

ApiClient::ApiClient(QObject *parent) : QObject(parent) {}

void ApiClient::setServer(const QString &value) {
	QString v = value.trimmed();
	while (v.endsWith(QLatin1Char('/')) && v.size() > 1) v.chop(1);
	m_server = v;
}

void ApiClient::setToken(const QString &value) { m_token = value.trimmed(); }

void ApiClient::request(const QString &method, const QString &path, const QUrlQuery &query,
						const QByteArray &body, Callback cb) {
	if (m_server.isEmpty()) {
		if (cb) cb({false, 0, false, {}, QStringLiteral("请先填写服务器地址")});
		return;
	}

	QUrl url(m_server + path);
	if (!query.isEmpty()) url.setQuery(query);

	QNetworkRequest req(url);
	// 桌面端使用独立的 desktop 客户端类型，避免被识别为手机 App
	req.setRawHeader("X-Client", "desktop");
	req.setRawHeader("Accept", "application/json");
	if (!m_token.isEmpty()) req.setRawHeader("Authorization", "Bearer " + m_token.toUtf8());
	if (!body.isEmpty()) req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
	req.setTransferTimeout(15000);

	QNetworkReply *reply = nullptr;
	if (method == QLatin1String("GET")) reply = m_nam.get(req);
	else if (method == QLatin1String("POST")) reply = m_nam.post(req, body);
	else if (method == QLatin1String("PUT")) reply = m_nam.put(req, body);
	else if (method == QLatin1String("DELETE")) reply = m_nam.deleteResource(req);
	if (!reply) {
		if (cb) cb({false, 0, false, {}, QStringLiteral("不支持的请求方法")});
		return;
	}

	connect(reply, &QNetworkReply::finished, this, [this, reply, cb, path] {
		reply->deleteLater();
		Result result;
		result.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
		const QByteArray raw = reply->readAll();
		QJsonParseError parseError;
		const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseError);
		if (parseError.error == QJsonParseError::NoError && doc.isObject()) result.data = doc.object();
		result.ok = result.status >= 200 && result.status < 300;
		result.unauthorized = result.status == 401;
		if (!result.ok) {
			result.error = result.data.value(QStringLiteral("error")).toString();
			if (result.error.isEmpty()) result.error = reply->errorString();
			// 域名解析失败、连接被拒绝、超时或地址格式错误统一提示地址无法访问
			if (result.status == 0) result.error = QStringLiteral("服务器地址无法访问");
		}
		// 登录/换绑邮箱接口的 401 是密码错误（业务错误），退出登录的 401 无需提示过期
		if (result.unauthorized && !m_token.isEmpty() && path != QLatin1String("/api/login") &&
			path != QLatin1String("/api/logout") &&
			path != QLatin1String("/api/me/email/code") &&
			path != QLatin1String("/api/me/email")) {
			emit sessionExpired();
		}
		if (cb) cb(result);
	});
}

namespace {
// 只用字符串字段构造请求体，避免依赖不同 Qt 版本的 initializer_list 构造函数
QByteArray jsonBytes(std::initializer_list<std::pair<QString, QString>> fields) {
	QJsonObject obj;
	for (const auto &field : fields) obj.insert(field.first, field.second);
	return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}
}

void ApiClient::getConfig(Callback cb) {
	request(QStringLiteral("GET"), QStringLiteral("/api/config"), {}, {}, cb);
}

void ApiClient::registerDevice(const QString &deviceId, const QString &device, Callback cb) {
	request(QStringLiteral("POST"), QStringLiteral("/api/device/register"), {},
			jsonBytes({{QStringLiteral("deviceId"), deviceId},
					  {QStringLiteral("device"), device}}),
			cb);
}

void ApiClient::login(const QString &username, const QString &password, const QString &device,
					  const QString &deviceId, Callback cb) {
	request(QStringLiteral("POST"), QStringLiteral("/api/login"), {},
			jsonBytes({{QStringLiteral("username"), username},
					  {QStringLiteral("password"), password},
					  {QStringLiteral("device"), device},
					  {QStringLiteral("deviceId"), deviceId}}),
			cb);
}

void ApiClient::registerAccount(const QString &username, const QString &email, const QString &code,
								const QString &password, const QString &device, const QString &deviceId,
								Callback cb) {
	request(QStringLiteral("POST"), QStringLiteral("/api/register"), {},
			jsonBytes({{QStringLiteral("username"), username},
					  {QStringLiteral("email"), email},
					  {QStringLiteral("code"), code},
					  {QStringLiteral("password"), password},
					  {QStringLiteral("device"), device},
					  {QStringLiteral("deviceId"), deviceId}}),
			cb);
}

void ApiClient::sendEmailCode(const QString &email, const QString &purpose, Callback cb) {
	request(QStringLiteral("POST"), QStringLiteral("/api/email-code"), {},
			jsonBytes({{QStringLiteral("email"), email}, {QStringLiteral("purpose"), purpose}}), cb);
}

void ApiClient::resetPassword(const QString &email, const QString &code, const QString &password,
							 Callback cb) {
	request(QStringLiteral("POST"), QStringLiteral("/api/reset-password"), {},
			jsonBytes({{QStringLiteral("email"), email},
					  {QStringLiteral("code"), code},
					  {QStringLiteral("newPassword"), password}}),
			cb);
}

void ApiClient::sendChangePasswordCode(Callback cb) {
	request(QStringLiteral("POST"), QStringLiteral("/api/me/password/code"), {}, {}, cb);
}

void ApiClient::changePassword(const QString &code, const QString &newPassword, Callback cb) {
	request(QStringLiteral("POST"), QStringLiteral("/api/me/password"), {},
			jsonBytes({{QStringLiteral("code"), code},
					  {QStringLiteral("newPassword"), newPassword}}),
			cb);
}

void ApiClient::sendChangeEmailCode(const QString &password, const QString &email, Callback cb) {
	request(QStringLiteral("POST"), QStringLiteral("/api/me/email/code"), {},
			jsonBytes({{QStringLiteral("password"), password},
					  {QStringLiteral("email"), email}}),
			cb);
}

void ApiClient::changeEmail(const QString &password, const QString &email, const QString &code,
							Callback cb) {
	request(QStringLiteral("POST"), QStringLiteral("/api/me/email"), {},
			jsonBytes({{QStringLiteral("password"), password},
					  {QStringLiteral("email"), email},
					  {QStringLiteral("code"), code}}),
			cb);
}

void ApiClient::logout(Callback cb) {
	request(QStringLiteral("POST"), QStringLiteral("/api/logout"), {}, {}, cb);
}

void ApiClient::heartbeat(Callback cb) {
	request(QStringLiteral("POST"), QStringLiteral("/api/heartbeat"), {}, {}, cb);
}

void ApiClient::getMe(Callback cb) {
	request(QStringLiteral("GET"), QStringLiteral("/api/me"), {}, {}, cb);
}

void ApiClient::getDevices(Callback cb) {
	request(QStringLiteral("GET"), QStringLiteral("/api/clipboard/devices"), {}, {}, cb);
}

void ApiClient::getSessions(int page, int pageSize, Callback cb) {
	QUrlQuery query;
	query.addQueryItem(QStringLiteral("page"), QString::number(page < 1 ? 1 : page));
	query.addQueryItem(QStringLiteral("page_size"), QString::number(pageSize < 1 ? 10 : pageSize));
	request(QStringLiteral("GET"), QStringLiteral("/api/console/sessions"), query, {}, cb);
}

void ApiClient::revokeSession(const QString &sessionId, Callback cb) {
	request(QStringLiteral("DELETE"),
			QStringLiteral("/api/console/sessions/") + sessionId, {}, {}, cb);
}

void ApiClient::revokeOtherSessions(Callback cb) {
	request(QStringLiteral("DELETE"), QStringLiteral("/api/console/sessions"), {}, {}, cb);
}

void ApiClient::getLatest(qint64 after, Callback cb) {
	QUrlQuery query;
	if (after > 0) query.addQueryItem(QStringLiteral("after"), QString::number(after));
	request(QStringLiteral("GET"), QStringLiteral("/api/clipboard"), query, {}, cb);
}

void ApiClient::getHistory(int limit, qint64 before, const QString &device, const QString &deviceId,
						   const QString &q, Callback cb) {
	QUrlQuery query;
	query.addQueryItem(QStringLiteral("limit"), QString::number(limit));
	if (before > 0) query.addQueryItem(QStringLiteral("before"), QString::number(before));
	if (!deviceId.isEmpty()) query.addQueryItem(QStringLiteral("deviceId"), deviceId);
	else if (!device.isEmpty()) query.addQueryItem(QStringLiteral("device"), device);
	if (!q.isEmpty()) query.addQueryItem(QStringLiteral("q"), q);
	request(QStringLiteral("GET"), QStringLiteral("/api/clipboard/history"), query, {}, cb);
}

void ApiClient::pushClip(const QString &content, const QString &device, const QString &deviceId,
						 const QString &clientId, Callback cb) {
	std::vector<std::pair<QString, QString>> fields{
		{QStringLiteral("content"), content},
		{QStringLiteral("contentType"), QStringLiteral("text/plain")},
		{QStringLiteral("source"), QStringLiteral("desktop")}};
	if (!device.isEmpty()) fields.push_back({QStringLiteral("device"), device});
	if (!deviceId.isEmpty()) fields.push_back({QStringLiteral("deviceId"), deviceId});
	if (!clientId.isEmpty()) fields.push_back({QStringLiteral("clientId"), clientId});
	QJsonObject body;
	for (const auto &field : fields) body.insert(field.first, field.second);
	request(QStringLiteral("POST"), QStringLiteral("/api/clipboard"), {},
			QJsonDocument(body).toJson(QJsonDocument::Compact), cb);
}

void ApiClient::deleteClip(qint64 id, const QString &device, const QString &deviceId, Callback cb) {
	QUrlQuery query;
	if (id > 0) query.addQueryItem(QStringLiteral("id"), QString::number(id));
	else if (!deviceId.isEmpty()) query.addQueryItem(QStringLiteral("deviceId"), deviceId);
	else if (!device.isEmpty()) query.addQueryItem(QStringLiteral("device"), device);
	request(QStringLiteral("DELETE"), QStringLiteral("/api/clipboard"), query, {}, cb);
}
