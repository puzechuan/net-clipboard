#include "MainWindow.h"

#include <QApplication>
#include <QDir>
#include <QIcon>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QStandardPaths>

namespace {

// 单实例标识：同一用户下只允许运行一个主进程
QString instanceKey() {
	return QStringLiteral("ZETAIClipboard-%1").arg(qEnvironmentVariable("USERNAME"));
}

// 通知已运行实例显示主窗口；连接失败返回 false
bool notifyRunningInstance() {
	QLocalSocket socket;
	socket.connectToServer(instanceKey());
	if (!socket.waitForConnected(1000)) return false;
	socket.write("activate");
	socket.flush();
	socket.waitForBytesWritten(1000);
	socket.disconnectFromServer();
	return true;
}

}  // namespace

int main(int argc, char *argv[]) {
	QApplication::setOrganizationName(QStringLiteral("ZETAI"));
	QApplication::setApplicationName(QStringLiteral("ZETAIClipboard"));
	QApplication::setApplicationVersion(QStringLiteral("1.0.0"));

	QApplication app(argc, argv);
	app.setWindowIcon(QIcon(QStringLiteral(":/icon.png")));
	// 关窗只隐藏到托盘，退出由托盘菜单触发
	QApplication::setQuitOnLastWindowClosed(false);

	// 单实例限制：先抢进程锁，抢不到说明已有实例在运行，唤醒它后直接退出
	const QString lockPath =
		QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
			.filePath(QStringLiteral("ZETAIClipboard.lock"));
	QLockFile lock(lockPath);
	lock.setStaleLockTime(30000);
	if (!lock.tryLock(200)) {
		notifyRunningInstance();
		return 0;
	}

	// 本地套接字：接收后续实例的唤醒请求
	QLocalServer::removeServer(instanceKey());
	QLocalServer server;
	server.listen(instanceKey());

	MainWindow window;
	QObject::connect(&server, &QLocalServer::newConnection, &app, [&server, &window] {
		while (QLocalSocket *conn = server.nextPendingConnection()) {
			conn->readAll();
			conn->disconnectFromServer();
			conn->deleteLater();
			window.bringToFront();
		}
	});

	window.show();
	return app.exec();
}
