#include "editor/UI/TaskPanel/TaskViewWidget.h"
#include "editor/Language.h"
#include "Core/Global/ServiceLocator.h"
#include "editor/UI/TaskPanel/ExtrudeTaskDialog.h"
#include "editor/UI/TaskPanel/SketchTaskDialog.h"
#include "editor/UI/TaskPanel/ThicknessTaskDialog.h"
#include "editor/UI/TaskPanel/FilletTask.h"
#include "editor/UI/TaskPanel/RevolutionTask.h"
#include "editor/UI/TaskPanel/DatumLineTask.h"
#include "editor/UI/TaskPanel/DatumPlaneTask.h"
#include "editor/UI/TaskPanel/PipeTask.h"
#include "editor/UI/TaskPanel/LoftTask.h"
#include "editor/UI/TaskPanel/HelixTask.h"
#include "feature/FeatureData.h"
#include "TopoShape.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
#include "feature/FeatureType.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
#include "editor/UI/TaskPanel/PolarPatternTask.h"
#include "editor/UI/TaskPanel/MirrorTask.h"
#include "editor/UI/TaskPanel/LinearPatternTask.h"
#include "editor/UI/TaskPanel/ShapeHelper.h"
#include "editor/UI/TaskPanel/SelectionTaskLauncher.h"
#include "editor/UI/TaskPanel/TaskSession.h"
#include "editor/UI/TaskPanel/PadInteraction.h"
#include "editor/UI/TaskPanel/FilletInteraction.h"
#include "editor/UI/TaskPanel/ChamferInteraction.h"
#include "editor/UI/TaskPanel/ChamferTask.h"


namespace MOON {
    BaseTaskDialog* createFeatureDialog(Feature* feature) {
        // The pad has no class of its own any more: its type is in the row.
        if (FeatureOps::IsType(*feature, "ExtrudeFeature")) {
            // Editing a pad that is already in the chain: the interaction is the one that exists,
            // the panel only edits it. Begin() builds nothing here - it puts the handles on the
            // pad that is already there, which is what the user drags.
            auto pad = std::make_unique<PadInteraction>(feature);
            pad->Begin();
            return new ExtrudeTaskDialog(std::move(pad));
        }

        // The sketch has no class of its own any more: its type is in the row.
        if (FeatureOps::IsType(*feature, "SketcherFeature")) {
			SketchTaskDialog* dialog = new SketchTaskDialog(nullptr, feature);
            return dialog;
        }

		// The thickness has no class of its own any more: its type is in the feature's row, so
		// this is what tells it apart (stage S5, docs/FeatureRebuild.md).
		const char* type = FeatureTypeOf(feature);
		if (type != nullptr && std::string(type) == "ThicknessFeature") {
			ThicknessTaskDialog* dialog = new ThicknessTaskDialog(nullptr, feature);
			return dialog;
		}
        // The fillet has no class of its own any more: its type is in the feature's row.
        if (FeatureOps::IsType(*feature, "FilletFeature")) {
            auto interaction = std::make_unique<FilletInteraction>(feature);
            interaction->Begin();
            return new FilletTask(std::move(interaction));
        }
        // The chamfer, the same way: it has no class of its own any more either.
        if (FeatureOps::IsType(*feature, "ChamferFeature")) {
            auto interaction = std::make_unique<ChamferInteraction>(feature);
            interaction->Begin();
            return new ChamferTask(std::move(interaction));
        }
        // The revolve has no class of its own any more: its type and its add-or-subtract flag
        // are in the feature's row.
        if (FeatureOps::IsType(*feature, "RevolveFeature")) {
            RevolutionTask* dialog = new RevolutionTask(
                FeatureOps::RevolveAddSubType(*feature) == 0
                    ? RevolutionType::ReAdditive : RevolutionType::ReSubtractive,
                nullptr, feature);
            return dialog;
        }
        // The datum line has no class of its own any more: its type is in the feature's row.
        if (FeatureOps::IsType(*feature, "DatumLineFeature")) {
            DatumLineTask* dialog = new DatumLineTask(nullptr, feature);
            return dialog;
        }
        // The datum plane has no class of its own any more: its type is in the row.
        if (FeatureOps::IsType(*feature, "DatumPlaneFeature")) {
            DatumPlaneTask* dialog = new DatumPlaneTask(nullptr, feature);
            return dialog;
        }
        // The pipe has no class of its own any more: type and add/cut are in the row.
        if (FeatureOps::IsType(*feature, "PipeFeature")) {
            PipeTask* dialog = new PipeTask(
                nullptr, FeatureOps::PipeAddSubType(*feature), feature);
            return dialog;
        }
        // The loft and the helix are edited in their own panels, the same way every other
        // feature is: without a case here, double clicking one of their rows in the tree
        // found nothing to open.
        // The loft has no class of its own any more: its type is in the row, and the
        // add-or-subtract flag is a parameter of it (see feature/FeatureOpsLoft.cpp).
        if (FeatureOps::IsType(*feature, "LoftFeature")) {
            FeatureData* data = feature->Data();
            return new LoftTask(
                nullptr, data != nullptr ? data->Integer("addSubType", 0) : 0, feature);
        }
        // The helix has no class of its own any more: type and add/cut are in the row.
        if (FeatureOps::IsType(*feature, "HelixFeature")) {
            return new HelixTask(
                nullptr, FeatureOps::HelixAddSubType(*feature), feature);
        }
        // The circular pattern has no class of its own any more: type and mode are in the row.
        if (FeatureOps::IsType(*feature, "PolarPatternFeature")) {
            PolarPatternTask* dialog = new PolarPatternTask(
                nullptr,
                static_cast<TransformMode>(FeatureOps::PolarMode(*feature)),
                feature);
            return dialog;
        }
        // The mirror has no class of its own any more: its type and its mode are in the row.
        if (FeatureOps::IsType(*feature, "MirrorFeature")) {
            MirrorTask* dialog = new MirrorTask(
                nullptr,
                static_cast<TransformMode>(FeatureOps::MirrorMode(*feature)),
                feature);
            return dialog;
        }
        // The linear pattern has no class of its own any more: type and mode are in the row.
        if (FeatureOps::IsType(*feature, "LinearPatternFeature")) {
            LinearPatternTask* dialog = new LinearPatternTask(
                nullptr,
                static_cast<TransformMode>(FeatureOps::LinearMode(*feature)),
                feature);
            return dialog;
        }
        return nullptr;
    }
    TaskViewWidget::TaskViewWidget(QWidget* parent)
        : QWidget(parent)
    {
        //setMinimumWidth(280);
        //setStyleSheet("background-color:#f0f0f0;");
		RegService(TaskViewWidget, *this);
        m_mainLayout = new QVBoxLayout(this);
        m_mainLayout->setContentsMargins(0, 0, 0, 0);
        m_mainLayout->setSpacing(0);

        // 滚动内容区
        QScrollArea* scrollArea = new QScrollArea;
        scrollArea->setWidgetResizable(true);
        scrollArea->setFrameShape(QFrame::NoFrame);

        m_contentWidget = new QWidget;
        m_contentLayout = new QVBoxLayout(m_contentWidget);
        m_contentLayout->setAlignment(Qt::AlignTop);
        scrollArea->setWidget(m_contentWidget);

        m_mainLayout->addWidget(scrollArea);

        // 底部按钮 仿FreeCAD
        QHBoxLayout* btnLay = new QHBoxLayout;
        QPushButton* btnOk = new QPushButton("OK");
        QPushButton* btnApply = new QPushButton("Apply");
        QPushButton* btnCancel = new QPushButton("Cancel");
        // The three buttons are the same in every task panel, so they follow the UI language
        // here rather than in each dialog.
        MOON::Language::SetText(btnOk, QStringLiteral("确定"), QStringLiteral("OK"));
        MOON::Language::SetText(btnApply, QStringLiteral("应用"), QStringLiteral("Apply"));
        MOON::Language::SetText(btnCancel, QStringLiteral("取消"), QStringLiteral("Cancel"));

        btnLay->addStretch();
        btnLay->addWidget(btnOk);
        btnLay->addWidget(btnApply);
        btnLay->addWidget(btnCancel);

        m_mainLayout->addLayout(btnLay);

        connect(btnOk, &QPushButton::clicked, this, &TaskViewWidget::clickOk);
        connect(btnApply, &QPushButton::clicked, this, &TaskViewWidget::clickApply);
        connect(btnCancel, &QPushButton::clicked, this, &TaskViewWidget::clickCancel);

        // Picking a face is a second way to start a task: the operation it can start is offered
        // in the viewport (see SelectionTaskLauncher), and the session is what holds it until the
        // user starts dragging.
        m_session = new TaskSession(*this);
        m_selectionLauncher = new SelectionTaskLauncher(*m_session, *this);
    }

    TaskViewWidget::~TaskViewWidget()
    {
        delete m_selectionLauncher;
        m_selectionLauncher = nullptr;
        delete m_session;
        m_session = nullptr;
    }

    void TaskViewWidget::setTaskDialog(BaseTaskDialog* dlg)
    {
        if (!dlg) return;
        // 清空旧任务
        clearTask();
        // 设置新任务
        m_currentTask = dlg;
        m_contentLayout->addWidget(m_currentTask);
    }

    void TaskViewWidget::clearTask()
    {
        if (m_currentTask)
        {
            m_contentLayout->removeWidget(m_currentTask);
            m_currentTask->deleteLater();
            m_currentTask = nullptr;
        }
    }
    bool TaskViewWidget::hasTask()
    {
        return m_currentTask != nullptr;
    }
    Feature* TaskViewWidget::editingFeature() const
    {
        // Every modelling panel takes its feature from ShapeHelper; the sketch panel
        // is not one of those and answers with nothing.
        auto* helper = dynamic_cast<ShapeHelper*>(m_currentTask);
        return helper != nullptr ? helper->getFeature() : nullptr;
    }
    void TaskViewWidget::clickCancel()
    {
        emit taskCancel();
        if (m_currentTask)
        {
            
            m_currentTask->clickCancel();
        }
        clearTask();
    }
    void TaskViewWidget::onSelectedFeature(void* feature)
    {
		if (!hasTask())
		{
            
            setTaskDialog(createFeatureDialog( static_cast<Feature*>(feature)));
		}
    }
    void TaskViewWidget::clickOk()
    {
        emit taskOk();
        if (m_currentTask)
        {
            m_currentTask->clickOk();
        }
        clearTask();
    }
    void TaskViewWidget::clickApply()
    {
        emit taskApply();
        if (m_currentTask)
        {
            m_currentTask->clickApply();
        }
    }
}
