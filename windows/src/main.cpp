#include "MainWindow.h"

#include <QApplication>
#include <QIcon>

int main(int argc, char *argv[]) {
	QApplication::setOrganizationName(QStringLiteral("ZETAI"));
	QApplication::setApplicationName(QStringLiteral("ZETAIClipboard"));
	QApplication::setApplicationVersion(QStringLiteral("1.0.0"));

	QApplication app(argc, argv);
	app.setWindowIcon(QIcon(QStringLiteral(":/icon.png")));
	// 关窗只隐藏到托盘，退出由托盘菜单触发
	QApplication::setQuitOnLastWindowClosed(false);

	MainWindow window;
	window.show();
	return app.exec();
}
