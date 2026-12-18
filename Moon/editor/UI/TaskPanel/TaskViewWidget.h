#pragma once
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QScrollArea>
#include "BaseTaskDialog.h"
#include "feature/FeatureRef.h"
namespace MOON {
    class Feature;
    class SelectionTaskLauncher;
    class TaskSession;
    class TaskViewWidget : public QWidget
    {
        Q_OBJECT
    public:
        explicit TaskViewWidget(QWidget* parent = nullptr);
        ~TaskViewWidget() override;

        // 切换任务UI
        void setTaskDialog(BaseTaskDialog* dlg);
        // 清空任务
        void clearTask();
        bool hasTask();
        /** The feature the panel that is open right now belongs to. Null when there
         * is no panel, or when the panel does not edit a feature (the sketch panel
         * works on its own sketch object). A caller that is about to delete features
         * asks for this: a panel holds its feature while it is open. */
		FeatureRef editingFeature() const;

    signals:
        void taskOk();
        void taskApply();
        void taskCancel();
    public slots:
        void clickOk();
        void clickApply();
        void clickCancel();
        void onSelectedFeature(quint64 featureHandle);
    private:
        QVBoxLayout* m_mainLayout;
        QWidget* m_contentWidget;
        QVBoxLayout* m_contentLayout;
        BaseTaskDialog* m_currentTask = nullptr;
        /** What task is going on: built, or only offered on a pick (see TaskSession). */
        TaskSession* m_session = nullptr;
        /** Offers the operation a picked face can start, instead of making the user find it in
         * the task bar (see SelectionTaskLauncher). */
        SelectionTaskLauncher* m_selectionLauncher = nullptr;
    };
}
