// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#include "console_panel.h"

#include <QColor>
#include <QFont>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QVBoxLayout>

#include <engine/debug/debug.h>
#include <engine/event_system/event_system.h>

ConsolePanel::ConsolePanel(QWidget* parent) : QWidget(parent)
{
	setObjectName("ConsolePanel");
	QVBoxLayout* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(2);

	QWidget* buttonRow = new QWidget(this);
	QHBoxLayout* buttonLayout = new QHBoxLayout(buttonRow);
	buttonLayout->setContentsMargins(2, 2, 2, 0);
	QPushButton* clearButton = new QPushButton("Clear", buttonRow);
	buttonLayout->addWidget(clearButton);
	buttonLayout->addStretch(1);
	layout->addWidget(buttonRow);

	m_output = new QPlainTextEdit(this);
	m_output->setReadOnly(true);
	m_output->setUndoRedoEnabled(false);
	m_output->setMaximumBlockCount(10000);
	m_output->setLineWrapMode(QPlainTextEdit::NoWrap);
	QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
	font.setPointSize(9);
	m_output->setFont(font);
	layout->addWidget(m_output, 1);

	QObject::connect(clearButton, &QPushButton::clicked, clearButton, [this]()
		{
			m_output->clear();
		});

	// Fill the view with what happened before the panel existed.
	for (const DebugHistory& history : Debug::GetDebugHistory())
	{
		QString message = QString::fromStdString(history.message);
		if (history.count > 1)
		{
			message = QString("[%1] %2").arg(history.count).arg(message);
		}
		AppendMessage(message, history.type);
	}

	Debug::GetOnDebugLogEvent().Bind(&ConsolePanel::OnDebugLog, this);
}

ConsolePanel::~ConsolePanel()
{
	Debug::GetOnDebugLogEvent().Unbind(&ConsolePanel::OnDebugLog, this);
}

void ConsolePanel::AppendMessage(const QString& message, DebugType debugType)
{
	QTextCharFormat format;
	if (debugType == DebugType::Warning)
	{
		format.setForeground(QColor(220, 180, 60));
	}
	else if (debugType == DebugType::Error)
	{
		format.setForeground(QColor(230, 80, 80));
	}

	QTextCursor cursor(m_output->document());
	cursor.movePosition(QTextCursor::End);
	cursor.insertText(message + QLatin1Char('\n'), format);

	m_output->verticalScrollBar()->setValue(m_output->verticalScrollBar()->maximum());
}

void ConsolePanel::OnDebugLog(const std::string& text, DebugType debugType)
{
	const QString message = QString::fromStdString(text);
	// The event may come from a worker thread. QMetaObject::invokeMethod with
	// this as context posts the lambda to the panel's (main) thread and drops
	// it automatically if the panel is destroyed first.
	QMetaObject::invokeMethod(this, [this, message, debugType]()
		{
			AppendMessage(message, debugType);
		}, Qt::QueuedConnection);
}
