#pragma once

#include <QDialog>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

// 与主页面一致的黑白圆角风格消息弹窗，替代系统 QMessageBox（避免英文按钮与默认样式）
namespace AppDialog {

inline QString styleSheet() {
	return QString::fromUtf8(R"(
#appDialogRoot { background: #ffffff; }
#appDialogTitle { font-size: 15px; font-weight: 700; color: #0b0b0b; }
#appDialogText { font-size: 13px; color: #4a4a4a; }
#appDialogGhost { background: #ffffff; color: #0b0b0b; border: 1px solid #e3e3e3; border-radius: 15px; padding: 7px 20px; font-size: 13px; font-weight: 600; }
#appDialogGhost:hover { background: #f6f6f6; }
#appDialogPrimary { background: #111111; color: #ffffff; border: none; border-radius: 15px; padding: 7px 22px; font-size: 13px; font-weight: 600; }
#appDialogPrimary:hover { background: #000000; }
#appDialogDanger { background: #dd3333; color: #ffffff; border: none; border-radius: 15px; padding: 7px 22px; font-size: 13px; font-weight: 600; }
#appDialogDanger:hover { background: #c62b2b; }
)");
}

// 确认弹窗：destructive=true 时确认按钮为红色
inline bool confirm(QWidget *parent, const QString &title, const QString &text,
					const QString &confirmText, bool destructive) {
	QDialog dialog(parent);
	dialog.setObjectName(QStringLiteral("appDialogRoot"));
	dialog.setWindowTitle(title);
	dialog.setWindowIcon(QIcon(QStringLiteral(":/icon.png")));
	dialog.setMinimumWidth(420);
	dialog.setStyleSheet(styleSheet());

	auto *root = new QVBoxLayout(&dialog);
	root->setContentsMargins(24, 20, 24, 18);
	root->setSpacing(16);

	auto *titleLabel = new QLabel(title, &dialog);
	titleLabel->setObjectName(QStringLiteral("appDialogTitle"));
	auto *textLabel = new QLabel(text, &dialog);
	textLabel->setObjectName(QStringLiteral("appDialogText"));
	textLabel->setWordWrap(true);
	root->addWidget(titleLabel);
	root->addWidget(textLabel);
	root->addStretch(1);

	auto *foot = new QHBoxLayout();
	foot->setSpacing(10);
	auto *cancelButton = new QPushButton(QStringLiteral("取消"), &dialog);
	cancelButton->setObjectName(QStringLiteral("appDialogGhost"));
	cancelButton->setCursor(Qt::PointingHandCursor);
	cancelButton->setDefault(true);  // 破坏性操作默认聚焦取消，避免误确认
	auto *confirmButton = new QPushButton(confirmText, &dialog);
	confirmButton->setObjectName(destructive ? QStringLiteral("appDialogDanger")
											  : QStringLiteral("appDialogPrimary"));
	confirmButton->setCursor(Qt::PointingHandCursor);
	foot->addStretch(1);
	foot->addWidget(cancelButton);
	foot->addWidget(confirmButton);
	root->addLayout(foot);

	QObject::connect(cancelButton, &QPushButton::clicked, &dialog, &QDialog::reject);
	QObject::connect(confirmButton, &QPushButton::clicked, &dialog, &QDialog::accept);
	return dialog.exec() == QDialog::Accepted;
}

// 提示弹窗（单按钮）
inline void message(QWidget *parent, const QString &title, const QString &text,
					bool warning) {
	QDialog dialog(parent);
	dialog.setObjectName(QStringLiteral("appDialogRoot"));
	dialog.setWindowTitle(title);
	dialog.setWindowIcon(QIcon(QStringLiteral(":/icon.png")));
	dialog.setMinimumWidth(420);
	dialog.setStyleSheet(styleSheet());

	auto *root = new QVBoxLayout(&dialog);
	root->setContentsMargins(24, 20, 24, 18);
	root->setSpacing(16);

	auto *titleLabel = new QLabel(title, &dialog);
	titleLabel->setObjectName(QStringLiteral("appDialogTitle"));
	auto *textLabel = new QLabel(text, &dialog);
	textLabel->setObjectName(QStringLiteral("appDialogText"));
	textLabel->setWordWrap(true);
	root->addWidget(titleLabel);
	root->addWidget(textLabel);
	root->addStretch(1);

	auto *foot = new QHBoxLayout();
	foot->setSpacing(10);
	auto *okButton = new QPushButton(QStringLiteral("知道了"), &dialog);
	okButton->setObjectName(QStringLiteral("appDialogPrimary"));
	okButton->setCursor(Qt::PointingHandCursor);
	okButton->setDefault(true);
	foot->addStretch(1);
	foot->addWidget(okButton);
	root->addLayout(foot);

	Q_UNUSED(warning);
	QObject::connect(okButton, &QPushButton::clicked, &dialog, &QDialog::accept);
	dialog.exec();
}

inline void info(QWidget *parent, const QString &title, const QString &text) {
	message(parent, title, text, false);
}

inline void warning(QWidget *parent, const QString &title, const QString &text) {
	message(parent, title, text, true);
}

}  // namespace AppDialog
