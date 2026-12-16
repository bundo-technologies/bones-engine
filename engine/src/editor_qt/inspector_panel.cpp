// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#include "inspector_panel.h"

#include "qt_editor_context.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFont>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariant>
#include <QWidget>

#include <editor/command/command_manager.h>
#include <editor/command/commands/create.h>
#include <editor/command/commands/delete.h>
#include <editor/command/commands/modify.h>
#include <editor/editor.h>
#include <editor/ui/reflective_data_to_draw.h>

#include <engine/class_registry/class_registry.h>
#include <engine/component.h>
#include <engine/event_system/event_system.h>
#include <engine/file_system/file.h>
#include <engine/file_system/file_reference.h>
#include <engine/game_elements/gameobject.h>
#include <engine/game_elements/gameplay_manager.h>
#include <engine/game_elements/transform.h>
#include <engine/math/vector3.h>
#include <engine/platform.h>
#include <engine/reflection/enum_utils.h>
#include <engine/reflection/reflection.h>
#include <engine/reflection/reflection_utils.h>
#include <engine/scene_management/scene_manager.h>

namespace
{
	template<typename T>
	struct ReferenceWrapperTraits;

	template<typename T>
	struct ReferenceWrapperTraits<std::reference_wrapper<T>>
	{
		using Type = T;
	};

	struct ReflectiveFieldContext
	{
		ReflectiveDataToDraw data;
		std::shared_ptr<void> keepAlive;
		std::shared_ptr<bool> skipHistoryRefresh;
		bool readOnly = false;
		int depth = 0;
	};

	ReflectiveFieldContext MakeContext(ReflectiveDataToDraw::OwnerTypeEnum ownerType, uint64_t ownerId, std::shared_ptr<void> keepAlive, const std::shared_ptr<bool>& skipHistoryRefresh)
	{
		ReflectiveFieldContext context;
		context.data.ownerType = ownerType;
		context.data.ownerUniqueId = ownerId;
		context.data.platform = AssetPlatform::AP_Standalone;
		context.keepAlive = std::move(keepAlive);
		context.skipHistoryRefresh = skipHistoryRefresh;
		return context;
	}

	template<typename T>
	QString ValueToText(const T& value)
	{
		if constexpr (std::is_same_v<T, std::string>)
		{
			return QString::fromStdString(value);
		}
		else if constexpr (std::is_same_v<T, uint64_t>)
		{
			return QString::number(static_cast<qulonglong>(value));
		}
		else if constexpr (std::is_same_v<T, float>)
		{
			return QString::number(static_cast<double>(value), 'g', 8);
		}
		else if constexpr (std::is_same_v<T, double>)
		{
			return QString::number(value, 'g', 10);
		}
		else
		{
			return QString::number(value);
		}
	}

	template<typename T>
	bool ParseText(const QString& text, T& out)
	{
		bool ok = false;
		if constexpr (std::is_same_v<T, std::string>)
		{
			out = text.toStdString();
			ok = true;
		}
		else if constexpr (std::is_same_v<T, uint64_t>)
		{
			out = static_cast<uint64_t>(text.toULongLong(&ok));
		}
		else if constexpr (std::is_same_v<T, float>)
		{
			out = text.toFloat(&ok);
		}
		else if constexpr (std::is_same_v<T, double>)
		{
			out = text.toDouble(&ok);
		}
		else if constexpr (std::is_same_v<T, int>)
		{
			out = text.toInt(&ok);
		}
		return ok;
	}

	template<typename T>
	void ApplyReflectiveChange(ReflectiveFieldContext context, T& value, T newValue)
	{
		// The command keeps the JSON snapshot of the whole root ReflectiveData,
		// so context.data must still contain the root entry in its stack.
		auto command = std::make_shared<ReflectiveChangeValueCommand<T>>(context.data, &value, value, newValue);
		if (context.skipHistoryRefresh)
		{
			*context.skipHistoryRefresh = true;
		}
		CommandManager::AddCommandAndExecute(command);
	}

	template<typename T>
	void AddScalarField(QVBoxLayout* layout, QWidget* parent, const QString& label, T& value, ReflectiveFieldContext context)
	{
		QWidget* row = new QWidget(parent);
		QHBoxLayout* rowLayout = new QHBoxLayout(row);
		rowLayout->setContentsMargins(0, 0, 0, 0);

		QLabel* nameLabel = new QLabel(label, row);
		nameLabel->setMinimumWidth(90);
		nameLabel->setWordWrap(true);
		rowLayout->addWidget(nameLabel);

		if (context.readOnly)
		{
			QLabel* valueLabel = new QLabel(ValueToText(value), row);
			valueLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
			rowLayout->addWidget(valueLabel, 1);
		}
		else
		{
			QLineEdit* edit = new QLineEdit(ValueToText(value), row);
			rowLayout->addWidget(edit, 1);

			QObject::connect(edit, &QLineEdit::editingFinished, edit, [edit, &value, context]()
				{
					T parsed{};
					if (!ParseText(edit->text(), parsed))
					{
						edit->setText(ValueToText(value));
						return;
					}
					if (parsed == value)
					{
						return;
					}
					ApplyReflectiveChange(context, value, parsed);
				});
		}

		layout->addWidget(row);
	}

	void AddBoolField(QVBoxLayout* layout, QWidget* parent, const QString& label, bool& value, ReflectiveFieldContext context)
	{
		QCheckBox* checkBox = new QCheckBox(label, parent);
		checkBox->setChecked(value);

		if (context.readOnly)
		{
			checkBox->setEnabled(false);
		}
		else
		{
			QObject::connect(checkBox, &QCheckBox::toggled, checkBox, [&value, context](bool checked)
				{
					if (checked == value)
					{
						return;
					}
					ApplyReflectiveChange(context, value, checked);
				});
		}

		layout->addWidget(checkBox);
	}

	void AddEnumField(QVBoxLayout* layout, QWidget* parent, const QString& label, int& value, uint64_t enumType, ReflectiveFieldContext context)
	{
		QWidget* row = new QWidget(parent);
		QHBoxLayout* rowLayout = new QHBoxLayout(row);
		rowLayout->setContentsMargins(0, 0, 0, 0);

		QLabel* nameLabel = new QLabel(label, row);
		nameLabel->setMinimumWidth(90);
		nameLabel->setWordWrap(true);
		rowLayout->addWidget(nameLabel);

		QComboBox* comboBox = new QComboBox(row);
		comboBox->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		comboBox->setMinimumContentsLength(8);
		comboBox->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
		const std::map<uint64_t, std::vector<EnumValueName>>& enumLists = EnumHelper::GetEnumStringsLists();
		const auto enumList = enumLists.find(enumType);
		if (enumList != enumLists.end())
		{
			for (const EnumValueName& enumValue : enumList->second)
			{
				comboBox->addItem(QString::fromStdString(enumValue.name), enumValue.value);
			}
		}
		const int currentIndex = comboBox->findData(value);
		if (currentIndex >= 0)
		{
			comboBox->setCurrentIndex(currentIndex);
		}
		comboBox->setEnabled(!context.readOnly);
		rowLayout->addWidget(comboBox, 1);

		QObject::connect(comboBox, QOverload<int>::of(&QComboBox::activated), comboBox, [comboBox, &value, context](int index)
			{
				const int newValue = comboBox->itemData(index).toInt();
				if (newValue == value)
				{
					return;
				}
				ApplyReflectiveChange(context, value, newValue);
			});

		layout->addWidget(row);
	}

	void BuildReflectiveFields(QVBoxLayout* layout, QWidget* parent, const ReflectiveData& data, ReflectiveFieldContext context);

	void AddNestedReflectiveField(QVBoxLayout* layout, QWidget* parent, const QString& label, Reflective& value, ReflectiveFieldContext context)
	{
		if (context.depth >= 16)
		{
			QLabel* tooDeepLabel = new QLabel(label + ": (nested too deep)", parent);
			tooDeepLabel->setEnabled(false);
			layout->addWidget(tooDeepLabel);
			return;
		}

		QGroupBox* groupBox = new QGroupBox(label, parent);
		QVBoxLayout* groupLayout = new QVBoxLayout(groupBox);
		groupLayout->setContentsMargins(6, 6, 6, 6);

		ReflectiveFieldContext childContext = context;
		childContext.depth++;
		BuildReflectiveFields(groupLayout, groupBox, value.GetReflectiveData(), childContext);
		layout->addWidget(groupBox);
	}

	void BuildReflectiveFields(QVBoxLayout* layout, QWidget* parent, const ReflectiveData& data, ReflectiveFieldContext context)
	{
		context.data.reflectiveDataStack.push_back(data);

		for (const ReflectiveEntry& entry : data)
		{
			if (!entry.isPublic || !entry.variable.has_value())
			{
				continue;
			}

			context.data.currentEntry = entry;
			const QString label = QString::fromStdString(QtEditorContext::PrettyVariableName(entry.variableName));

			std::visit([&](const auto& wrapped)
				{
					using WrappedType = std::decay_t<decltype(wrapped)>;
					using ValueType = typename ReferenceWrapperTraits<WrappedType>::Type;
					ValueType& value = wrapped.get();

					if constexpr (std::is_same_v<ValueType, int>)
					{
						if (entry.isEnum)
						{
							AddEnumField(layout, parent, label, value, entry.typeId, context);
						}
						else
						{
							AddScalarField<int>(layout, parent, label, value, context);
						}
					}
					else if constexpr (std::is_same_v<ValueType, uint64_t>)
					{
						AddScalarField<uint64_t>(layout, parent, label, value, context);
					}
					else if constexpr (std::is_same_v<ValueType, float>)
					{
						AddScalarField<float>(layout, parent, label, value, context);
					}
					else if constexpr (std::is_same_v<ValueType, double>)
					{
						AddScalarField<double>(layout, parent, label, value, context);
					}
					else if constexpr (std::is_same_v<ValueType, bool>)
					{
						AddBoolField(layout, parent, label, value, context);
					}
					else if constexpr (std::is_same_v<ValueType, std::string>)
					{
						AddScalarField<std::string>(layout, parent, label, value, context);
					}
					else if constexpr (std::is_base_of_v<Reflective, ValueType>)
					{
						AddNestedReflectiveField(layout, parent, label, static_cast<Reflective&>(value), context);
					}
					else if constexpr (std::is_same_v<ValueType, std::shared_ptr<FileReference>>)
					{
						QString fileName = "None";
						if (value)
						{
							const std::shared_ptr<File>& file = value->GetFile();
							if (file)
							{
								fileName = QString::fromStdString(file->GetFileName() + file->GetFileExtension());
							}
						}
						QLabel* fileLabel = new QLabel(label + ": " + fileName, parent);
						fileLabel->setWordWrap(true);
						fileLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
						layout->addWidget(fileLabel);
					}
					else
					{
						QLabel* unsupportedLabel = new QLabel(label + ": (unsupported)", parent);
						unsupportedLabel->setWordWrap(true);
						unsupportedLabel->setEnabled(false);
						layout->addWidget(unsupportedLabel);
					}
				}, entry.variable.value());
		}

		context.data.reflectiveDataStack.pop_back();
	}

	void AddVector3Editor(QVBoxLayout* layout, QWidget* parent, const QString& label, const Vector3& initialValue,
		std::function<Vector3()> currentValue, std::function<void(const Vector3&, const Vector3&)> apply,
		const std::shared_ptr<bool>& skipHistoryRefresh)
	{
		QGroupBox* groupBox = new QGroupBox(label, parent);
		QGridLayout* groupLayout = new QGridLayout(groupBox);
		groupLayout->setContentsMargins(4, 4, 4, 4);
		groupLayout->setHorizontalSpacing(4);
		groupLayout->setVerticalSpacing(2);

		QDoubleSpinBox* xSpinBox = new QDoubleSpinBox(groupBox);
		QDoubleSpinBox* ySpinBox = new QDoubleSpinBox(groupBox);
		QDoubleSpinBox* zSpinBox = new QDoubleSpinBox(groupBox);

		for (QDoubleSpinBox* spinBox : { xSpinBox, ySpinBox, zSpinBox })
		{
			spinBox->setRange(-1000000.0, 1000000.0);
			spinBox->setDecimals(4);
			spinBox->setSingleStep(0.1);
			spinBox->setKeyboardTracking(false);
			// No buttons: the three fields must fit in a 360 px dock.
			spinBox->setButtonSymbols(QAbstractSpinBox::NoButtons);
			spinBox->setMinimumWidth(0);
			spinBox->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		}
		xSpinBox->setPrefix("X ");
		ySpinBox->setPrefix("Y ");
		zSpinBox->setPrefix("Z ");

		xSpinBox->setValue(initialValue.x);
		ySpinBox->setValue(initialValue.y);
		zSpinBox->setValue(initialValue.z);

		groupLayout->addWidget(xSpinBox, 0, 0);
		groupLayout->addWidget(ySpinBox, 0, 1);
		groupLayout->addWidget(zSpinBox, 1, 0, 1, 2);
		groupLayout->setColumnStretch(0, 1);
		groupLayout->setColumnStretch(1, 1);

		const auto commit = [xSpinBox, ySpinBox, zSpinBox, currentValue, apply, skipHistoryRefresh]()
			{
				const Vector3 oldValue = currentValue();
				const Vector3 newValue(static_cast<float>(xSpinBox->value()), static_cast<float>(ySpinBox->value()), static_cast<float>(zSpinBox->value()));
				if (newValue == oldValue)
				{
					return;
				}
				if (skipHistoryRefresh)
				{
					*skipHistoryRefresh = true;
				}
				apply(newValue, oldValue);
			};

		QObject::connect(xSpinBox, QOverload<double>::of(&QDoubleSpinBox::valueChanged), groupBox, [commit](double) { commit(); });
		QObject::connect(ySpinBox, QOverload<double>::of(&QDoubleSpinBox::valueChanged), groupBox, [commit](double) { commit(); });
		QObject::connect(zSpinBox, QOverload<double>::of(&QDoubleSpinBox::valueChanged), groupBox, [commit](double) { commit(); });

		layout->addWidget(groupBox);
	}

	void AddTransformSection(QVBoxLayout* layout, QWidget* parent, const std::shared_ptr<GameObject>& gameObject,
		const std::shared_ptr<bool>& skipHistoryRefresh)
	{
		const std::shared_ptr<Transform> transform = gameObject->GetTransform();
		if (!transform)
		{
			return;
		}

		QLabel* title = new QLabel("Transform", parent);
		QFont titleFont = title->font();
		titleFont.setBold(true);
		title->setFont(titleFont);
		layout->addWidget(title);

		// The generic ReflectiveChangeValueCommand only resolves owners of type
		// GameObject/Component/FileReference, and Transform is not one of them.
		// Use the dedicated Transform commands so the matrix and undo stay valid.
		AddVector3Editor(layout, parent, "Local Position", transform->GetLocalPosition(),
			[transform]() { return transform->GetLocalPosition(); },
			[gameObject](const Vector3& newValue, const Vector3& oldValue)
			{
				CommandManager::AddCommandAndExecute(std::make_shared<InspectorTransformSetPositionCommand>(gameObject->GetUniqueId(), newValue, oldValue, true));
			}, skipHistoryRefresh);

		AddVector3Editor(layout, parent, "Local Rotation", transform->GetLocalEulerAngles(),
			[transform]() { return transform->GetLocalEulerAngles(); },
			[gameObject](const Vector3& newValue, const Vector3& oldValue)
			{
				CommandManager::AddCommandAndExecute(std::make_shared<InspectorTransformSetRotationCommand>(gameObject->GetUniqueId(), newValue, oldValue, true));
			}, skipHistoryRefresh);

		AddVector3Editor(layout, parent, "Local Scale", transform->GetLocalScale(),
			[transform]() { return transform->GetLocalScale(); },
			[gameObject](const Vector3& newValue, const Vector3& oldValue)
			{
				CommandManager::AddCommandAndExecute(std::make_shared<InspectorTransformSetLocalScaleCommand>(gameObject->GetUniqueId(), newValue, oldValue));
			}, skipHistoryRefresh);
	}

	void AddComponentSection(QVBoxLayout* layout, QWidget* parent, const std::shared_ptr<Component>& component,
		const std::shared_ptr<bool>& skipHistoryRefresh)
	{
		QGroupBox* groupBox = new QGroupBox(QString::fromStdString(component->GetComponentName()), parent);
		QVBoxLayout* groupLayout = new QVBoxLayout(groupBox);

		QWidget* header = new QWidget(groupBox);
		QHBoxLayout* headerLayout = new QHBoxLayout(header);
		headerLayout->setContentsMargins(0, 0, 0, 0);

		QCheckBox* enabledCheckBox = new QCheckBox("Enabled", header);
		enabledCheckBox->setChecked(component->IsEnabled());
		QPushButton* removeButton = new QPushButton("Remove", header);
		headerLayout->addWidget(enabledCheckBox);
		headerLayout->addStretch(1);
		headerLayout->addWidget(removeButton);
		groupLayout->addWidget(header);

		QObject::connect(enabledCheckBox, &QCheckBox::toggled, enabledCheckBox, [component, skipHistoryRefresh](bool checked)
			{
				if (checked == component->IsEnabled())
				{
					return;
				}
				if (skipHistoryRefresh)
				{
					*skipHistoryRefresh = true;
				}
				CommandManager::AddCommandAndExecute(std::make_shared<InspectorItemSetActiveCommand<Component>>(*component, checked));
			});

		QObject::connect(removeButton, &QPushButton::clicked, removeButton, [component]()
			{
				CommandManager::AddCommandAndExecute(std::make_shared<InspectorDeleteComponentCommand>(*component));
			});

		ReflectiveFieldContext context = MakeContext(ReflectiveDataToDraw::OwnerTypeEnum::Component, component->GetUniqueId(), component, skipHistoryRefresh);
		BuildReflectiveFields(groupLayout, groupBox, component->GetReflectiveData(), context);

		layout->addWidget(groupBox);
	}

	void BuildGameObjectInspector(QVBoxLayout* layout, QWidget* parent, const std::shared_ptr<GameObject>& gameObject,
		const std::shared_ptr<bool>& skipHistoryRefresh)
	{
		QWidget* header = new QWidget(parent);
		QHBoxLayout* headerLayout = new QHBoxLayout(header);
		headerLayout->setContentsMargins(0, 0, 0, 0);

		QCheckBox* activeCheckBox = new QCheckBox("Active", header);
		activeCheckBox->setChecked(gameObject->IsActive());
		QLineEdit* nameEdit = new QLineEdit(QString::fromStdString(gameObject->GetName()), header);
		headerLayout->addWidget(activeCheckBox);
		headerLayout->addWidget(nameEdit, 1);
		layout->addWidget(header);

		QObject::connect(activeCheckBox, &QCheckBox::toggled, activeCheckBox, [gameObject, skipHistoryRefresh](bool checked)
			{
				if (checked == gameObject->IsActive())
				{
					return;
				}
				if (skipHistoryRefresh)
				{
					*skipHistoryRefresh = true;
				}
				CommandManager::AddCommandAndExecute(std::make_shared<InspectorItemSetActiveCommand<GameObject>>(*gameObject, checked));
			});

		QObject::connect(nameEdit, &QLineEdit::editingFinished, nameEdit, [gameObject, nameEdit, skipHistoryRefresh]()
			{
				const std::string newName = nameEdit->text().toStdString();
				std::string& currentName = gameObject->GetName();
				if (newName == currentName)
				{
					return;
				}

				ReflectiveDataToDraw dataToDraw;
				dataToDraw.ownerType = ReflectiveDataToDraw::OwnerTypeEnum::GameObject;
				dataToDraw.ownerUniqueId = gameObject->GetUniqueId();
				dataToDraw.platform = AssetPlatform::AP_Standalone;
				ReflectiveData rootData = static_cast<Reflective&>(*gameObject).GetReflectiveData();
				dataToDraw.currentEntry = ReflectionUtils::GetReflectiveEntryByName(rootData, "name");
				dataToDraw.reflectiveDataStack.push_back(rootData);

				std::string newValue = newName;
				auto command = std::make_shared<ReflectiveChangeValueCommand<std::string>>(dataToDraw, &currentName, currentName, newValue);
				if (skipHistoryRefresh)
				{
					*skipHistoryRefresh = true;
				}
				CommandManager::AddCommandAndExecute(command);
			});

		AddTransformSection(layout, parent, gameObject, skipHistoryRefresh);

		const uint32_t componentCount = gameObject->GetComponentCount();
		for (uint32_t componentIndex = 0; componentIndex < componentCount; ++componentIndex)
		{
			const std::shared_ptr<Component> component = gameObject->GetComponent(static_cast<int>(componentIndex));
			if (component)
			{
				AddComponentSection(layout, parent, component, skipHistoryRefresh);
			}
		}

		QWidget* addRow = new QWidget(parent);
		QVBoxLayout* addLayout = new QVBoxLayout(addRow);
		addLayout->setContentsMargins(0, 0, 0, 0);
		QComboBox* componentComboBox = new QComboBox(addRow);
		// Long component names must not force a horizontal scrollbar.
		componentComboBox->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		componentComboBox->setMinimumContentsLength(8);
		componentComboBox->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
		for (const std::string& componentName : ClassRegistry::GetComponentNames())
		{
			componentComboBox->addItem(QString::fromStdString(componentName));
		}
		QPushButton* addButton = new QPushButton("Add Component", addRow);
		addLayout->addWidget(componentComboBox);
		addLayout->addWidget(addButton);
		layout->addWidget(addRow);

		QObject::connect(addButton, &QPushButton::clicked, addButton, [gameObject, componentComboBox]()
			{
				if (componentComboBox->count() == 0)
				{
					return;
				}
				auto command = std::make_shared<InspectorAddComponentCommand>(*gameObject, componentComboBox->currentText().toStdString());
				CommandManager::AddCommandAndExecute(command);
			});
	}

	void BuildFileInspector(QVBoxLayout* layout, QWidget* parent, const std::shared_ptr<FileReference>& fileReference,
		const std::shared_ptr<bool>& skipHistoryRefresh)
	{
		const std::shared_ptr<File>& file = fileReference->GetFile();
		const QString titleText = file
			? QString::fromStdString(file->GetFileName() + file->GetFileExtension())
			: QString("File %1").arg(static_cast<qulonglong>(fileReference->GetFileId()));

		QLabel* title = new QLabel(titleText, parent);
		QFont titleFont = title->font();
		titleFont.setBold(true);
		title->setFont(titleFont);
		layout->addWidget(title);

		QLabel* idLabel = new QLabel(QString("File id: %1").arg(static_cast<qulonglong>(fileReference->GetFileId())), parent);
		idLabel->setEnabled(false);
		layout->addWidget(idLabel);

		ReflectiveFieldContext context = MakeContext(ReflectiveDataToDraw::OwnerTypeEnum::FileReference, fileReference->GetFileId(), fileReference, skipHistoryRefresh);
		context.readOnly = true;
		BuildReflectiveFields(layout, parent, fileReference->GetReflectiveData(), context);
	}

	void DisposeContent(QWidget* content)
	{
		if (!content)
		{
			return;
		}

		// Destroying a focused QLineEdit can emit editingFinished; block every
		// signal first so a rebuild never executes a command by accident.
		content->blockSignals(true);
		const QList<QWidget*> children = content->findChildren<QWidget*>();
		for (QWidget* child : children)
		{
			child->blockSignals(true);
		}

		QWidget* focused = QApplication::focusWidget();
		if (focused && (focused == content || content->isAncestorOf(focused)))
		{
			focused->clearFocus();
		}

		delete content;
	}
}

InspectorPanel::InspectorPanel(QWidget* parent) : QWidget(parent)
{
	setObjectName("InspectorPanel");
	QVBoxLayout* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);

	m_scroll = new QScrollArea(this);
	m_scroll->setWidgetResizable(true);
	m_scroll->setFrameShape(QFrame::NoFrame);
	layout->addWidget(m_scroll);

	m_content = new QWidget();
	m_scroll->setWidget(m_content);

	Editor::GetOnSelectionChangedEvent().Bind(&InspectorPanel::OnSelectionChanged, this);
	CommandManager::GetOnHistoryChangedEvent().Bind(&InspectorPanel::OnHistoryChanged, this);
	SceneManager::GetOnSceneChangedEvent().Bind(&InspectorPanel::OnSceneChanged, this);
	GameplayManager::GetOnGameStateChangedEvent().Bind(&InspectorPanel::OnGameStateChanged, this);

	ScheduleRefresh();
}

InspectorPanel::~InspectorPanel()
{
	Editor::GetOnSelectionChangedEvent().Unbind(&InspectorPanel::OnSelectionChanged, this);
	CommandManager::GetOnHistoryChangedEvent().Unbind(&InspectorPanel::OnHistoryChanged, this);
	SceneManager::GetOnSceneChangedEvent().Unbind(&InspectorPanel::OnSceneChanged, this);
	GameplayManager::GetOnGameStateChangedEvent().Unbind(&InspectorPanel::OnGameStateChanged, this);
}

void InspectorPanel::ScheduleRefresh()
{
	if (m_refreshScheduled)
	{
		return;
	}

	m_refreshScheduled = true;
	QTimer::singleShot(0, this, [this]()
		{
			m_refreshScheduled = false;
			Refresh();
		});
}

void InspectorPanel::Refresh()
{
	if (m_refreshing)
	{
		return;
	}
	QScopedValueRollback<bool> refreshingGuard(m_refreshing, true);

	const int scrollValue = m_scroll->verticalScrollBar()->value();
	QWidget* oldContent = m_scroll->takeWidget();
	m_content = nullptr;
	DisposeContent(oldContent);

	m_content = new QWidget();
	QVBoxLayout* layout = new QVBoxLayout(m_content);
	layout->setContentsMargins(8, 8, 8, 8);
	layout->setSpacing(6);

	const std::vector<std::weak_ptr<GameObject>>& selectedGameObjects = Editor::GetSelectedGameObjects();
	if (selectedGameObjects.size() == 1)
	{
		const std::shared_ptr<GameObject> gameObject = selectedGameObjects[0].lock();
		if (gameObject)
		{
			BuildGameObjectInspector(layout, m_content, gameObject, m_skipHistoryRefresh);
		}
		else
		{
			layout->addWidget(new QLabel("The selected GameObject no longer exists.", m_content));
		}
	}
	else if (selectedGameObjects.size() > 1)
	{
		layout->addWidget(new QLabel(QString("%1 GameObjects selected").arg(static_cast<qulonglong>(selectedGameObjects.size())), m_content));
	}
	else if (const std::shared_ptr<FileReference> fileReference = Editor::GetSelectedFileReference())
	{
		BuildFileInspector(layout, m_content, fileReference, m_skipHistoryRefresh);
	}
	else
	{
		layout->addWidget(new QLabel("Select a GameObject or a file to inspect it.", m_content));
	}

	layout->addStretch(1);
	m_scroll->setWidget(m_content);
	m_scroll->verticalScrollBar()->setValue(scrollValue);
}

void InspectorPanel::OnSelectionChanged()
{
	ScheduleRefresh();
}

void InspectorPanel::OnHistoryChanged()
{
	// A command issued by one of our fields already updated the widget; do
	// not rebuild the panel (and lose the focus/scroll) for it. Undo/redo and
	// commands from elsewhere still refresh normally.
	if (m_skipHistoryRefresh && *m_skipHistoryRefresh)
	{
		*m_skipHistoryRefresh = false;
		return;
	}
	ScheduleRefresh();
}

void InspectorPanel::OnSceneChanged()
{
	ScheduleRefresh();
}

void InspectorPanel::OnGameStateChanged()
{
	ScheduleRefresh();
}
