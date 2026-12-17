#include "SketchTaskDialog.h"
#include "core/FeatureEntity.h"
#include "core/geometry/GeometryService.h"
#include "TaskBox.h"
#include "editor/UI/PropertyPanel/Collapsiblegroupboxwidget.h"
#include "Sketcher/SketcherObjManager.h"
#include "Sketcher/SketcherObj.h"
#include "Sketcher/SketcherObjWidget.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
#include "Widgets/BoolProperty.h"
#include "Widgets/ColorPickerProperty.h"
#include "Widgets/SliderFloatProperty.h"
#include "core/ViewTool.h"
#include "core/log.h"
#include "core/Global/ServiceLocator.h"
#include "editor/Toolbar/sketchToolbar.h"
#include "Interactive/Widgets/SketchPlane.h"
#include <QLabel>
#include <QLineEdit>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QListWidget>
#include <QStringList>
#include <QTimer>
#include <QIcon>
#include <QToolButton>
#include <QHBoxLayout>
#include <QLabel>
#include <QEvent>
#include <QColor>
#include <QCursor>
#include <QMenu>
#include <Eigen/Core>
#include <cstdio>
#include <vector>
#include <functional>
#include <set>
namespace MOON {
	static QColor abgrToQColor(const Eigen::Vector4<uint8_t>& c)
	{
		return QColor(c[3], c[2], c[1], c[0]);
	}
	static Eigen::Vector4<uint8_t> qColorToAbgr(const QColor& c)
	{
		return Eigen::Vector4<uint8_t>(
			static_cast<uint8_t>(c.alpha()),
			static_cast<uint8_t>(c.blue()),
			static_cast<uint8_t>(c.green()),
			static_cast<uint8_t>(c.red())
		);
	}
	static QString constraintIconPath(Sketcher::ConstraintType type)
	{
		const QString prefix = ":/widgets/icons/constraint/";
		switch (type) {
		case Sketcher::ConstraintType::Coincident:
			return prefix + "Constraint_Coincident.svg";
		case Sketcher::ConstraintType::Horizontal:
			return prefix + "Constraint_Horizontal.svg";
		case Sketcher::ConstraintType::Vertical:
			return prefix + "Constraint_Vertical.svg";
		case Sketcher::ConstraintType::Parallel:
			return prefix + "Constraint_Parallel.svg";
		case Sketcher::ConstraintType::Tangent:
			return prefix + "Constraint_Tangent.svg";
		case Sketcher::ConstraintType::Distance:
			return prefix + "Constraint_Length.svg";
		case Sketcher::ConstraintType::DistanceX:
			return prefix + "Constraint_DistanceX.svg";
		case Sketcher::ConstraintType::DistanceY:
			return prefix + "Constraint_VerticalDistance.svg";
		case Sketcher::ConstraintType::Angle:
			return prefix + "Constraint_InternalAngle.svg";
		case Sketcher::ConstraintType::Perpendicular:
			return prefix + "Constraint_Perpendicular.svg";
		case Sketcher::ConstraintType::Radius:
			return prefix + "Constraint_Radius.svg";
		case Sketcher::ConstraintType::Equal:
			return prefix + "Constraint_EqualLength.svg";
		case Sketcher::ConstraintType::PointOnObject:
			return prefix + "Constraint_PointOnObject.svg";
		case Sketcher::ConstraintType::Symmetric:
			return prefix + "Constraint_Symmetric.svg";
		case Sketcher::ConstraintType::Diameter:
			return prefix + "Constraint_Diameter.svg";
		case Sketcher::ConstraintType::Block:
			return prefix + "Constraint_Block.svg";
		default:
			return QString();
		}
	}
	static QString curveIconPath(const Part::Geometry* g)
	{
		if (!g) {
			return QString();
		}
		const QString prefix = ":/widgets/icons/";
		if (g->is<Part::GeomLineSegment>()) {
			return prefix + "Sketcher_CreateLine.svg";
		}
		if (g->is<Part::GeomArcOfCircle>()) {
			return prefix + "Sketcher_CreateArc.svg";
		}
		if (g->is<Part::GeomCircle>()) {
			return prefix + "Sketcher_CreateCircle.svg";
		}
		if (g->is<Part::GeomEllipse>() || g->is<Part::GeomArcOfEllipse>()) {
			return prefix + "Sketcher_CreateEllipseByCenter.svg";
		}
		if (g->is<Part::GeomBSplineCurve>()) {
			return prefix + "Sketcher_CreateBSpline.svg";
		}
		if (g->is<Part::GeomPoint>()) {
			return prefix + "Sketcher_CreatePoint.svg";
		}
		return QString();
	}

    class SketchTaskDialog::Internal
    {
    public:
        Internal(SketchTaskDialog* s) :self(s) {
            auto f = self->getFeature();
            if (f) {
                //
                feature = f;
                // Opening the sketch for editing: this dialog owns the widget that does
                // it (see ensureWidget).
                if (SketcherObjWidget* w = ensureWidget()) {
                    w->beginEdit();
                }

            }
            else
            {
                // A sketch that does not exist yet is created here and belongs to this
                // dialog until OK hands it to the document (see dropUncommittedFeature).
                isCreateFeature = true;
                feature = SketcherObjManager::instance().CreateSketcherFeature();
                //MOON::FeatureOps::SketcherObjectOf(*feature)->setActive(true);
				self->setFeature(feature);
                Feature* baseFeature = nullptr;
                std::vector<std::string>subValues;
                ViewTool::getSelectedBasedFeature(baseFeature, subValues);
                if (baseFeature) {
                    feature->setBaseFeature(baseFeature);
                    feature->setSubValues(subValues);
                    Part::TopoShape face = feature->getBaseTopoFaceShape();
                    const Geometry::GeometryResult result
                        = GeometryService::Get().QueryFacePlane(face.getShape());
                    // A face that gives no plane keeps the fallback the default gp_Pln used
                    // to stand for: origin (0, 0, 0), +Z normal and +X/+Y in-plane axes.
                    SketcherPlane2D plane;
                    if (result.ok) {
                        plane.normal = Base::Vector3d{ result.direction.x, result.direction.y, result.direction.z };
                        plane.origin = Base::Vector3d{ result.point.x, result.point.y, result.point.z };
                        plane.xAxis = Base::Vector3d{ result.xAxis.x, result.xAxis.y, result.xAxis.z };
                        plane.yAxis = Base::Vector3d{ result.yAxis.x, result.yAxis.y, result.yAxis.z };
                    }
                    else {
                        plane.normal = Base::Vector3d{ 0.0, 0.0, 1.0 };
                        plane.origin = Base::Vector3d{ 0.0, 0.0, 0.0 };
                        plane.xAxis = Base::Vector3d{ 1.0, 0.0, 0.0 };
                        plane.yAxis = Base::Vector3d{ 0.0, 1.0, 0.0 };
                    }
                    MOON::FeatureOps::SketcherObjectOf(*feature)->setPlane(plane);
                }
                else
                {
					behaviour = new SketchPlane("selectPlane");
                    behaviour->AddObserver(SketchPlaneEvent::SelectPlane,self, &SketchTaskDialog::onSelectPlane);
                }
            }
            SketcherObjManager::instance().setCurrentActiveSketcherFeature(feature);
        }
        ~Internal() {
            if (widget) {
                widget->setActive(false);
                widget.reset();
            }
            // Closing the sketch leaves its tools: the buttons (external geometry has
            // one of its own) and the tool widgets they switch on would otherwise stay
            // pressed into the next session - and they reach the sketch through the
            // manager, which is about to forget this one. Only while this sketch is
            // still the one being edited: the panel destroys its dialog with
            // deleteLater, so by the time this runs the task panel may already have
            // opened another sketch, whose tools must not be taken down here.
            if (SketcherObjManager::instance().GetCurrentActiveSketcherFeature() == feature) {
                GetService(SketchToolbar).disableAllHandlers();
            }
            if (behaviour) {
                delete behaviour;
            }
            // Whatever is left of a sketch this dialog created goes with it: the panel
            // is also taken down by paths that never call clickCancel (picking another
            // feature in the tree, for instance), and each of them has to leave the
            // document exactly like Cancel does.
            dropUncommittedFeature();
        }
        /** Drops the feature, its sketch and its actors when this dialog created them
         * and OK never committed them.
         *
         * A new sketch is registered - it lists itself in the feature body and the
         * manager hands it to the drawing tools - from the moment it is constructed,
         * so an abandoned one has to be unregistered again or the whole chain of it
         * is left behind: the feature, the geometry the user drew into it and the
         * actors it spawned in the scene. Calling this twice is harmless. */
        void dropUncommittedFeature()
        {
            if (!isCreateFeature || committed || feature == nullptr) {
                return;
            }
            // The widget first: it holds the sketch's pointer and keeps drawing and
            // editing it every frame until the panel is really gone (the task panel
            // destroys the dialog with deleteLater), so it must not outlive the data.
            if (widget) {
                widget->setActive(false);
                widget.reset();
            }
            // The manager is what the drawing tools ask for the sketch being edited,
            // and what the modelling panels look the last sketch up in: it has to
            // forget this one before it is freed.
            SketcherObjManager::instance().removeSketcherFeature(feature);
            // The actor and, through the scene, the topology actors hanging under it.
            // The feature body is handled by the destructor, which unlists the feature.
            FeatureEntity::RemoveFromScene(*feature);
            delete feature;
            feature = nullptr;
            self->setFeature(nullptr);
        }
    private:
        friend SketchTaskDialog;
        SketchTaskDialog* self = nullptr;
        Feature* feature = nullptr;
        SketchPlane* behaviour = nullptr;
        /** True when the feature above was created by this dialog, i.e. when the user
         * asked for a new sketch rather than opened an existing one. */
        bool isCreateFeature = false;
        /** Set by clickOk: from there on the document owns the sketch, so the
         * destructor leaves it alone. */
        bool committed = false;
        /** The widget that edits this sketch: born with the dialog, destroyed with it
         * (nothing else holds it - the feature and the sketch data do not know it). */
        std::unique_ptr<SketcherObjWidget> widget;
        /** Builds the widget that edits the sketch of this dialog. It belongs to this
         * dialog and nothing else holds it: the tools of a sketch take what they need
         * from the sketch data and from the picking module, not from here. */
        SketcherObjWidget* ensureWidget()
        {
            if (!widget && feature != nullptr) {
                widget = std::make_unique<SketcherObjWidget>(MOON::FeatureOps::SketcherObjectOf(*feature));
            }
            return widget.get();
        }
    };

    SketchTaskDialog::SketchTaskDialog(QWidget* parent, Feature* feature)
        : ParamTaskDialog(parent),mInternal(new Internal(this)),ShapeHelper(feature)
    {
        PropertyComponent* sketchGroup = addGroupParam("Sketch");
        addParam(
            new BoolProperty(
                "Draw Grid",
                sketchGroup,
                BoolProperty::Style::InviwoRect
            )
        );
        addParam(
            new BoolProperty(
                "Snap To Grid",
                sketchGroup,
                BoolProperty::Style::InviwoRect
            )
        );
        addParam(new ColorPickerProperty("Grid Minor Color", sketchGroup));
        addParam(new ColorPickerProperty("Grid Major Color", sketchGroup));
        auto* gridWidth = new SliderFloatProperty("Grid Line Width", sketchGroup, 0.5f, 10.0f);
        gridWidth->setStep(0.1f);
        addParam(gridWidth);
        // How wide one grid cell is on screen: the step is picked from this, so
        // raising it means fewer, coarser cells at the same zoom.
        auto* gridTarget = new SliderFloatProperty("Grid Target Px", sketchGroup, 4.0f, 120.0f);
        gridTarget->setStep(1.0f);
        addParam(gridTarget);
        addParam(new ColorPickerProperty("Point Color", sketchGroup));
        addParam(new ColorPickerProperty("Preselect Color", sketchGroup));
        addParam(new ColorPickerProperty("Select Color", sketchGroup));
        addParam(new ColorPickerProperty("Curve Color", sketchGroup));
        addParam(new ColorPickerProperty("Construction Color", sketchGroup));
        addParam(new ColorPickerProperty("External Color", sketchGroup));
        addParam(new ColorPickerProperty("Axis X Color", sketchGroup));
        addParam(new ColorPickerProperty("Axis Y Color", sketchGroup));
        addParam(new ColorPickerProperty("Constraint Color", sketchGroup));
        auto* curveWidth = new SliderFloatProperty("Curve Line Width", sketchGroup, 0.5f, 10.0f);
        curveWidth->setStep(0.1f);
        addParam(curveWidth);
        auto* axisWidth = new SliderFloatProperty("Axis Line Width", sketchGroup, 0.5f, 10.0f);
        axisWidth->setStep(0.1f);
        addParam(axisWidth);
        auto* pointSize = new SliderFloatProperty("Point Size", sketchGroup, 2.0f, 40.0f);
        pointSize->setStep(0.5f);
        addParam(pointSize);
        addGroupParam("Constraints");
        addGroupParam("Curves");
        addGroupParam("External Geometry");
        addGroupParam("Sketch Axes");
        buildUi();

        mConstraintList = new QListWidget(this);
        mCurveList = new QListWidget(this);
        mExternalList = new QListWidget(this);
        mSolverStatus = new QLabel(this);
        mSolverStatus->setWordWrap(true);
        mSolverStatus->setTextFormat(Qt::RichText);
        mConstraintList->setMinimumHeight(110);
        mCurveList->setMinimumHeight(110);
        mExternalList->setMinimumHeight(80);
        auto attachList = [this](const QString& groupName, QListWidget* list) {
            const auto it = groupToIndex.find(groupName);
            if (it != groupToIndex.end()) {
                auto* group = m_comps[it->second].first;
                group->setCollapsed(false);
                group->addSubWidget(list);
            }
        };
        // The solver's verdict is attached before the constraint list, so it reads as
        // the heading of that list: the degree of freedom count and what is wrong with
        // the constraints below it.
        {
            const auto it = groupToIndex.find("Constraints");
            if (it != groupToIndex.end()) {
                auto* group = m_comps[it->second].first;
                group->addSubWidget(mSolverStatus);
            }
        }
        attachList("Constraints", mConstraintList);
        attachList("Curves", mCurveList);
        attachList("External Geometry", mExternalList);

        // The sketch frame: a face carries an arbitrary pair of axes in its surface, so lining a
        // sketch up with another CAD's frame means turning it. The turn is applied to the plane
        // itself, which is what every tool and every constraint reads.
        {
            const auto it = groupToIndex.find("Sketch Axes");
            if (it != groupToIndex.end()) {
                auto* group = m_comps[it->second].first;
                group->setCollapsed(false);
                auto* host = new QWidget(this);
                auto* row = new QHBoxLayout(host);
                row->setContentsMargins(0, 0, 0, 0);
                auto* rotate = new QPushButton(QStringLiteral("\u7ed5 Z \u65cb\u8f6c 90\u00b0"), host);
                auto* info = new QLabel(host);
                info->setWordWrap(true);
                row->addWidget(rotate);
                row->addStretch();
                group->addSubWidget(host);
                group->addSubWidget(info);

                auto refresh = [this, info]() {
                    auto* object = mInternal->feature != nullptr ? MOON::FeatureOps::SketcherObjectOf(*mInternal->feature) : nullptr;
                    if (object == nullptr) {
                        return;
                    }
                    const SketcherPlane2D& plane = object->plane();
                    info->setText(QStringLiteral("X (%1, %2, %3)\nY (%4, %5, %6)")
                        .arg(plane.xAxis.x, 0, 'f', 2).arg(plane.xAxis.y, 0, 'f', 2).arg(plane.xAxis.z, 0, 'f', 2)
                        .arg(plane.yAxis.x, 0, 'f', 2).arg(plane.yAxis.y, 0, 'f', 2).arg(plane.yAxis.z, 0, 'f', 2));
                };

                connect(rotate, &QPushButton::clicked, this, [this, refresh]() {
                    auto* object = mInternal->feature != nullptr ? MOON::FeatureOps::SketcherObjectOf(*mInternal->feature) : nullptr;
                    if (object == nullptr) {
                        return;
                    }
                    // 90 degrees about the normal is Rodrigues with cos = 0, sin = 1: the new X is
                    // n x x (the normal is unit and x is perpendicular to it), the new Y is n x X.
                    SketcherPlane2D plane = object->plane();
                    const Base::Vector3d n = plane.normal;
                    const Base::Vector3d x = plane.xAxis;
                    const Base::Vector3d xRot(
                        n.y * x.z - n.z * x.y,
                        n.z * x.x - n.x * x.z,
                        n.x * x.y - n.y * x.x);
                    plane.xAxis = xRot;
                    plane.yAxis = Base::Vector3d(
                        n.y * xRot.z - n.z * xRot.y,
                        n.z * xRot.x - n.x * xRot.z,
                        n.x * xRot.y - n.y * xRot.x);
                    object->setPlane(plane);
                    refresh();
                });
                refresh();
            }
        }


        mRefreshTimer = new QTimer(this);
        mRefreshTimer->setInterval(300);
        connect(mRefreshTimer, &QTimer::timeout, this, [this]() { refreshLists(); });
        mRefreshTimer->start();
        mCurveList->setMouseTracking(true);
        mCurveList->viewport()->setMouseTracking(true);
        mCurveList->setStyleSheet(
            "QListWidget { background: transparent; border: none; outline: 0; }"
            "QListWidget::item { height: 20px; padding-left: 2px; }"
            "QListWidget::item:hover { background-color: #cfe2f5; color: #202020; }"
            "QListWidget::item:selected { background-color: #7ab2e8; color: white; }"
        );
        mExternalList->setStyleSheet(
            "QListWidget { background: transparent; border: none; outline: 0; }"
            "QListWidget::item { height: 20px; padding-left: 2px; }"
        );
        connect(mCurveList, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
            if (mInternal && mInternal->feature) {
                const int geoId = item->data(Qt::UserRole).toInt();
                MOON::FeatureOps::SketcherObjectOf(*mInternal->feature)->selectGeo(geoId);
            }
        });
        connect(mCurveList, &QListWidget::itemEntered, this, [this](QListWidgetItem* item) {
            if (mInternal && mInternal->feature) {
                const int geoId = item->data(Qt::UserRole).toInt();
                MOON::FeatureOps::SketcherObjectOf(*mInternal->feature)->setPreselect(geoId);
            }
        });
        refreshLists();
    }

    SketchTaskDialog::~SketchTaskDialog()
    {
        delete mInternal;
    }

    QVariant SketchTaskDialog::getParamValue(const QString& propertyName)
    {
        if (propertyName == "Sketch:Draw Grid" && mInternal->feature) {
            return QVariant::fromValue(MOON::FeatureOps::SketcherObjectOf(*mInternal->feature)->isDrawGrid());
        }
        if (propertyName == "Sketch:Snap To Grid" && mInternal->feature) {
            return QVariant::fromValue(MOON::FeatureOps::SketcherObjectOf(*mInternal->feature)->isSnapToGrid());
        }
        if (propertyName == "Sketch:Grid Target Px" && mInternal->feature) {
            return QVariant::fromValue(MOON::FeatureOps::SketcherObjectOf(*mInternal->feature)->gridTargetPx());
        }
        if (mInternal && mInternal->feature) {
            const auto& opt = mInternal->ensureWidget()->drawOption();
            if (propertyName == "Sketch:Grid Minor Color") {
                return QVariant::fromValue(abgrToQColor(opt.gridMinorColor));
            }
            if (propertyName == "Sketch:Grid Major Color") {
                return QVariant::fromValue(abgrToQColor(opt.gridMajorColor));
            }
            if (propertyName == "Sketch:Grid Line Width") {
                return QVariant::fromValue(opt.gridLineWidth);
            }
            if (propertyName == "Sketch:Point Color") {
                return QVariant::fromValue(abgrToQColor(opt.pointColor));
            }
            if (propertyName == "Sketch:Preselect Color") {
                return QVariant::fromValue(abgrToQColor(opt.preselectColor));
            }
            if (propertyName == "Sketch:Select Color") {
                return QVariant::fromValue(abgrToQColor(opt.selectColor));
            }
            if (propertyName == "Sketch:Curve Color") {
                return QVariant::fromValue(abgrToQColor(opt.curveColor));
            }
            if (propertyName == "Sketch:Construction Color") {
                return QVariant::fromValue(abgrToQColor(opt.constructionColor));
            }
            if (propertyName == "Sketch:External Color") {
                return QVariant::fromValue(abgrToQColor(opt.externalColor));
            }
            if (propertyName == "Sketch:Axis X Color") {
                return QVariant::fromValue(abgrToQColor(opt.xAxisColor));
            }
            if (propertyName == "Sketch:Axis Y Color") {
                return QVariant::fromValue(abgrToQColor(opt.yAxisColor));
            }
            if (propertyName == "Sketch:Constraint Color") {
                return QVariant::fromValue(abgrToQColor(opt.constraintColor));
            }
            if (propertyName == "Sketch:Curve Line Width") {
                return QVariant::fromValue(opt.curveLineWidth);
            }
            if (propertyName == "Sketch:Axis Line Width") {
                return QVariant::fromValue(opt.axisLineWidth);
            }
            if (propertyName == "Sketch:Point Size") {
                return QVariant::fromValue(opt.pointSize);
            }
        }
        return QVariant();
    }

    void SketchTaskDialog::setParamValue(const QString& propertyName, const QVariant& value)
    {
        if (propertyName == "Sketch:Draw Grid" && mInternal->feature) {
            MOON::FeatureOps::SketcherObjectOf(*mInternal->feature)->setDrawGrid(value.value<bool>());
        }
        if (propertyName == "Sketch:Snap To Grid" && mInternal->feature) {
            MOON::FeatureOps::SketcherObjectOf(*mInternal->feature)->setSnapToGrid(value.value<bool>());
        }
        if (propertyName == "Sketch:Grid Target Px" && mInternal->feature) {
            MOON::FeatureOps::SketcherObjectOf(*mInternal->feature)->setGridTargetPx(value.toFloat());
        }
        if (mInternal && mInternal->feature) {
            auto& opt = mInternal->ensureWidget()->drawOption();
            if (propertyName == "Sketch:Grid Minor Color") {
                opt.gridMinorColor = qColorToAbgr(value.value<QColor>());
            }
            else if (propertyName == "Sketch:Grid Major Color") {
                opt.gridMajorColor = qColorToAbgr(value.value<QColor>());
            }
            else if (propertyName == "Sketch:Grid Line Width") {
                opt.gridLineWidth = value.toFloat();
            }
            else if (propertyName == "Sketch:Point Color") {
                opt.pointColor = qColorToAbgr(value.value<QColor>());
            }
            else if (propertyName == "Sketch:Preselect Color") {
                opt.preselectColor = qColorToAbgr(value.value<QColor>());
            }
            else if (propertyName == "Sketch:Select Color") {
                opt.selectColor = qColorToAbgr(value.value<QColor>());
            }
            else if (propertyName == "Sketch:Curve Color") {
                opt.curveColor = qColorToAbgr(value.value<QColor>());
            }
            else if (propertyName == "Sketch:Construction Color") {
                opt.constructionColor = qColorToAbgr(value.value<QColor>());
            }
            else if (propertyName == "Sketch:External Color") {
                opt.externalColor = qColorToAbgr(value.value<QColor>());
            }
            else if (propertyName == "Sketch:Axis X Color") {
                opt.xAxisColor = qColorToAbgr(value.value<QColor>());
            }
            else if (propertyName == "Sketch:Axis Y Color") {
                opt.yAxisColor = qColorToAbgr(value.value<QColor>());
            }
            else if (propertyName == "Sketch:Constraint Color") {
                opt.constraintColor = qColorToAbgr(value.value<QColor>());
            }
            else if (propertyName == "Sketch:Curve Line Width") {
                opt.curveLineWidth = value.toFloat();
            }
            else if (propertyName == "Sketch:Axis Line Width") {
                opt.axisLineWidth = value.toFloat();
            }
            else if (propertyName == "Sketch:Point Size") {
                opt.pointSize = value.toFloat();
            }
        }
    }

    
    void SketchTaskDialog::clickOk()
    {
        mInternal->ensureWidget()->finishEdit();
        // The drawing tools belong to the finished session too.
        GetService(SketchToolbar).disableAllHandlers();
        // By type, through FeatureOps (stage S4/S5 of docs/FeatureRebuild.md): a feature is a row,
        // not a class, so the virtual Feature::execute() is a no-op. Every other task panel commits
        // through FeatureOps::Execute; this was the one place that still called the virtual, and
        // the sketch was never built - the committed shape stayed empty, so nothing was drawn and
        // the topology tree had no leaves.
        MOON::FeatureOps::Execute(*mInternal->feature);
        mInternal->feature->makeDone();
        // The document owns the sketch from here on - it is in the body and in the
        // tree - so closing the panel must not drop it (see dropUncommittedFeature).
        mInternal->committed = true;
    }
    void SketchTaskDialog::clickApply()
    {
    }
    void SketchTaskDialog::clickCancel()
    {
        // The panel itself is destroyed later (deleteLater), so the sketch this dialog
        // created goes now: everything that holds it - the drawing tools through the
        // manager, the tree panel rebuilding the chain - has to see it gone.
        mInternal->dropUncommittedFeature();
    }
    void SketchTaskDialog::onSelectPlane()
    {
        if (mInternal->behaviour) {
            MOON::FeatureOps::SketcherObjectOf(*mInternal->feature)->setPlane(mInternal->behaviour->getSelectPlane());
        }
    }
    void SketchTaskDialog::refreshLists()
    {
        if (!mInternal || !mInternal->feature || !mConstraintList || !mCurveList
            || !mExternalList) {
            return;
        }
        SketcherObj* obj = MOON::FeatureOps::SketcherObjectOf(*mInternal->feature);
        if (!obj) {
            return;
        }
        updateSolverStatus(obj);

     	QStringList constraintLines;
        QStringList constraintIconPaths;
        std::vector<bool> constraintVisible;
        std::vector<SketcherObj::ConstraintStatus> constraintStatus;
        for (int i = 0; i < obj->getConstraintCount(); ++i) {
            const Sketcher::Constraint* c = obj->getConstraint(i);
            if (!c) {
                continue;
            }
            constraintIconPaths << constraintIconPath(c->Type);
            constraintVisible.push_back(c->isVisible);
            // The solver's diagnosis of this row, so a sketch that cannot be solved
            // says which constraint is to blame instead of only going red in the
            // viewport.
            constraintStatus.push_back(obj->getConstraintStatus(i));
            QString line = QString("%1  %2").arg(i).arg(c->typeToString().c_str());
            if (c->First != Sketcher::GeoEnum::GeoUndef) {
                line += QString("  F%1/%2").arg(c->First).arg(static_cast<int>(c->FirstPos));
            }
            if (c->Second != Sketcher::GeoEnum::GeoUndef) {
                line += QString("  S%1/%2").arg(c->Second).arg(static_cast<int>(c->SecondPos));
            }
            if (c->Third != Sketcher::GeoEnum::GeoUndef) {
                line += QString("  T%1/%2").arg(c->Third).arg(static_cast<int>(c->ThirdPos));
            }
            if (c->isDimensional()) {
                char buf[48] = { 0 };
                std::snprintf(buf, sizeof(buf), " = %.2f", c->getValue());
                line += buf;
            }
            switch (constraintStatus.back()) {
            case SketcherObj::ConstraintStatus::Conflicting:
                line += "   [conflict]";
                break;
            case SketcherObj::ConstraintStatus::Malformed:
                line += "   [malformed]";
                break;
            case SketcherObj::ConstraintStatus::Redundant:
                line += "   [redundant]";
                break;
            case SketcherObj::ConstraintStatus::PartiallyRedundant:
                line += "   [partly redundant]";
                break;
            case SketcherObj::ConstraintStatus::Ok:
                break;
            }
            constraintLines << line;
        }

        QStringList curveLines;
        QStringList curveIconPaths;
        std::vector<bool> curveVisible;
        for (int i = 0; i <= obj->getHighestCurveIndex(); ++i) {
            const Part::Geometry* g = obj->getGeometry(i);
            if (!g) {
                continue;
            }
            curveIconPaths << curveIconPath(g);
            curveVisible.push_back(obj->isGeometryVisible(i));
            QString typeName;
            if (g->is<Part::GeomLineSegment>()) {
                typeName = "Line";
            }
            else if (g->is<Part::GeomArcOfCircle>()) {
                typeName = "Arc";
            }
            else if (g->is<Part::GeomCircle>()) {
                typeName = "Circle";
            }
            else if (g->is<Part::GeomEllipse>()) {
                typeName = "Ellipse";
            }
            else if (g->is<Part::GeomBSplineCurve>()) {
                typeName = "BSpline";
            }
            else if (g->is<Part::GeomPoint>()) {
                typeName = "Point";
            }
            else {
                typeName = "Curve";
            }
            curveLines << QString("%1  %2").arg(i).arg(typeName);
        }

        // External geometry: the curves brought in from another feature. Only the
        // curves are stored (the tool that computed them - see
        // DrawSketchHandlerExternalGeometry - does not keep the reference they came
        // from), so a row is a curve: that is what a constraint names and what the
        // user can drop again.
        QStringList externalLines;
        const auto typeNameOf = [](const Part::Geometry* g) -> QString {
            if (g->is<Part::GeomLineSegment>()) {
                return "Line";
            }
            if (g->is<Part::GeomArcOfCircle>()) {
                return "Arc";
            }
            if (g->is<Part::GeomCircle>()) {
                return "Circle";
            }
            if (g->is<Part::GeomEllipse>()) {
                return "Ellipse";
            }
            if (g->is<Part::GeomBSplineCurve>()) {
                return "BSpline";
            }
            if (g->is<Part::GeomPoint>()) {
                return "Point";
            }
            return "Curve";
        };
        for (int i = 0; i < obj->getExternalGeometryCount(); ++i) {
            const Part::Geometry* external = obj->getExternalGeometry(i);
            if (external == nullptr) {
                continue;
            }
            externalLines << QString("%1  %2  [external]")
                .arg(i)
                .arg(typeNameOf(external));
        }

        // The solver's verdict is part of what is shown, so it is part of the cache
        // key: a solve that turns a constraint from fine into redundant has to rebuild
        // the rows even though their text did not change.
        QString statusKey;
        for (const SketcherObj::ConstraintStatus status : constraintStatus) {
            statusKey += QString::number(static_cast<int>(status));
        }
        const QString cache = constraintLines.join(QStringLiteral("\n"))
            + QStringLiteral("|") + statusKey
            + QStringLiteral("|")
            + curveLines.join(QStringLiteral("\n")) + QStringLiteral("|")
            + externalLines.join(QStringLiteral("\n"));
        if (cache == mListCache && mCurveList->count() == curveLines.size()) {
            syncCurveListSelection();
            return;
        }
        mListCache = cache;
        const QIcon eyeOpen(":/entityTree/icons/pqEyeball.svg");
        const QIcon eyeClosed(":/entityTree/icons/pqEyeballClosed.svg");
        const auto addEyeRow = [&](
            QListWidget* list,
            const QIcon& typeIcon,
            const QString& text,
            bool visible,
            int userData,
            const std::function<void(bool)>& onToggled,
            const QString& textColor = QString(),
            const QString& tooltip = QString()
        ) {
            auto* item = new QListWidgetItem();
            item->setData(Qt::UserRole, userData);
            auto* row = new QWidget(list);
            auto* rowLayout = new QHBoxLayout(row);
            rowLayout->setContentsMargins(2, 2, 2, 2);
            rowLayout->setSpacing(6);
            auto* eye = new QToolButton(row);
            eye->setCheckable(true);
            eye->setAutoRaise(true);
            eye->setChecked(visible);
            eye->setIcon(visible ? eyeOpen : eyeClosed);
            eye->setToolTip(visible ? "Hide" : "Show");
            eye->setIconSize(QSize(20, 20));
            eye->setStyleSheet(
                "QToolButton { border: none; background: transparent; padding: 0px; }"
            );
            QLabel* typeLabel = nullptr;
            if (!typeIcon.isNull()) {
                typeLabel = new QLabel(row);
                typeLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
                typeLabel->setPixmap(typeIcon.pixmap(24, 24));
            }
            auto* label = new QLabel(text, row);
            label->setAttribute(Qt::WA_TransparentForMouseEvents, true);
            if (!textColor.isEmpty()) {
                label->setStyleSheet(QString("color: %1;").arg(textColor));
            }
            if (!tooltip.isEmpty()) {
                label->setToolTip(tooltip);
            }
            rowLayout->addWidget(eye);
            if (typeLabel) {
                rowLayout->addWidget(typeLabel);
            }
            rowLayout->addWidget(label, 1);
            if (list == mConstraintList) {
                // Right click drops the constraint. The row is the widget the click
                // lands on (the labels are transparent to the mouse), so it carries the
                // menu: the list is the only place a constraint can be taken back
                // without hunting for the geometry it was put on.
                row->setContextMenuPolicy(Qt::CustomContextMenu);
                connect(
                    row,
                    &QWidget::customContextMenuRequested,
                    this,
                    [this, userData](const QPoint&) {
                        if (!mInternal || !mInternal->feature) {
                            return;
                        }
                        QMenu menu(this);
                        QAction* remove = menu.addAction("Delete constraint");
                        // Opened at the cursor: the request position is in the row's own
                        // coordinates, and the row is rebuilt whenever the list changes.
                        if (menu.exec(QCursor::pos()) == remove) {
                            MOON::FeatureOps::SketcherObjectOf(*mInternal->feature)->removeConstraint(userData);
                            mListCache.clear();
                            refreshLists();
                        }
                    }
                );
            }
            if (list == mCurveList) {
                const QVariant rowRef = QVariant::fromValue<QWidget*>(row);
                const auto installHoverFilter = [this, &rowRef](QWidget* w) {
                    w->setProperty("_curveRowWidget", rowRef);
                    w->installEventFilter(this);
                };
                row->setProperty("_curveRowId", userData);
                installHoverFilter(row);
                installHoverFilter(eye);
                if (typeLabel) {
                    installHoverFilter(typeLabel);
                }
                installHoverFilter(label);
            }
            connect(eye, &QToolButton::toggled, this, [=](bool on) {
                eye->setIcon(on ? eyeOpen : eyeClosed);
                onToggled(on);
            });
            item->setFlags(item->flags() | Qt::ItemIsSelectable);
            item->setSizeHint(row->sizeHint());
            list->addItem(item);
            list->setItemWidget(item, row);
        };

        mConstraintList->clear();
        for (int i = 0; i < constraintLines.size(); ++i) {
            QString colour;
            QString tooltip;
            switch (constraintStatus[i]) {
            case SketcherObj::ConstraintStatus::Conflicting:
                colour = "#ff6b6b";
                tooltip = "The solver cannot satisfy this together with the other "
                    "constraints of the sketch.";
                break;
            case SketcherObj::ConstraintStatus::Malformed:
                colour = "#ff6b6b";
                tooltip = "The solver cannot make sense of this constraint "
                    "(missing element or value).";
                break;
            case SketcherObj::ConstraintStatus::Redundant:
                colour = "#e8c46b";
                tooltip = "Something else in the sketch already enforces this, so it "
                    "adds no degree of freedom.";
                break;
            case SketcherObj::ConstraintStatus::PartiallyRedundant:
                colour = "#e8c46b";
                tooltip = "Part of this is already enforced by the other constraints.";
                break;
            case SketcherObj::ConstraintStatus::Ok:
                break;
            }
            addEyeRow(
                mConstraintList,
                constraintIconPaths[i].isEmpty() ? QIcon() : QIcon(constraintIconPaths[i]),
                constraintLines[i],
                constraintVisible[i],
                i,
                [obj, i](bool on) { obj->setConstraintVisible(i, on); },
                colour,
                tooltip
            );
        }
        mCurveList->clear();
        for (int i = 0; i < curveLines.size(); ++i) {
            addEyeRow(
                mCurveList,
                curveIconPaths[i].isEmpty() ? QIcon() : QIcon(curveIconPaths[i]),
                curveLines[i],
                curveVisible[i],
                i,
                [obj, i](bool on) { obj->setGeometryVisible(i, on); }
            );
        }
        // External geometry: the row shows the sub-shape the reference points at and
        // a button that drops it again (there is no per-entry visibility to toggle -
        // the entry either exists or it does not).
        mExternalList->clear();
        for (int i = 0; i < externalLines.size(); ++i) {
            auto* item = new QListWidgetItem();
            item->setData(Qt::UserRole, i);
            auto* row = new QWidget(mExternalList);
            auto* rowLayout = new QHBoxLayout(row);
            rowLayout->setContentsMargins(2, 2, 2, 2);
            rowLayout->setSpacing(6);
            auto* remove = new QToolButton(row);
            remove->setAutoRaise(true);
            remove->setText(QString::fromUtf8("\u00d7"));
            remove->setToolTip("Remove the reference");
            remove->setStyleSheet(
                "QToolButton { border: none; background: transparent; padding: 0px 4px; "
                "font-size: 16px; }"
            );
            auto* label = new QLabel(externalLines[i], row);
            label->setAttribute(Qt::WA_TransparentForMouseEvents, true);
            label->setToolTip(
                "Geometry of another feature, brought into this sketch. It is fixed: "
                "the sketch can constrain to it but never change it.");
            rowLayout->addWidget(remove);
            rowLayout->addWidget(label, 1);
            connect(remove, &QToolButton::clicked, this, [this, obj, i]() {
                obj->removeExternalGeometry(i);
                mListCache.clear();
                refreshLists();
            });
            item->setSizeHint(row->sizeHint());
            mExternalList->addItem(item);
            mExternalList->setItemWidget(item, row);
        }
        syncCurveListSelection();
    }
    void SketchTaskDialog::updateSolverStatus(SketcherObj* p_sketch)
    {
        if (mSolverStatus == nullptr || p_sketch == nullptr) {
            return;
        }
        const int dof = p_sketch->getDegreesOfFreedom();
        QString head;
        QString colour;
        if (dof < 0) {
            head = QString("Over-constrained (%1)").arg(dof);
            colour = "#ff6b6b";
        }
        else if (dof == 0) {
            head = "Fully constrained";
            colour = "#8fdc8f";
        }
        else {
            head = QString("Under-constrained: %1 degree%2 of freedom")
                .arg(dof)
                .arg(dof == 1 ? "" : "s");
            colour = "#e8c46b";
        }

        QStringList problems;
        if (p_sketch->hasConflictingConstraints()) {
            problems << "<span style='color:#ff6b6b'>conflicting</span>";
        }
        if (p_sketch->hasMalformedConstraints()) {
            problems << "<span style='color:#ff6b6b'>malformed</span>";
        }
        if (p_sketch->hasRedundantConstraints()) {
            problems << "<span style='color:#e8c46b'>redundant</span>";
        }
        if (p_sketch->hasPartiallyRedundantConstraints()) {
            problems << "<span style='color:#e8c46b'>partly redundant</span>";
        }
        QString html = QString("<span style='color:%1'>%2</span>").arg(colour, head);
        if (!problems.isEmpty()) {
            html += QString(" &mdash; ") + problems.join(QStringLiteral(", "));
        }
        mSolverStatus->setText(html);
    }
    void SketchTaskDialog::syncCurveListSelection()
    {
        if (!mInternal || !mInternal->feature || !mCurveList) {
            return;
        }
        SketcherObj* obj = MOON::FeatureOps::SketcherObjectOf(*mInternal->feature);
        if (!obj) {
            return;
        }
        std::set<int> selected;
        for (int geoId : obj->getSelectIds()) {
            selected.insert(geoId);
        }
        for (int row = 0; row < mCurveList->count(); ++row) {
            QListWidgetItem* item = mCurveList->item(row);
            if (!item) {
                continue;
            }
            const int geoId = item->data(Qt::UserRole).toInt();
            item->setSelected(selected.count(geoId) != 0);
        }
    }
    bool SketchTaskDialog::eventFilter(QObject* watched, QEvent* event)
    {
        if (!watched || (event->type() != QEvent::Enter && event->type() != QEvent::Leave)) {
            return QWidget::eventFilter(watched, event);
        }
        auto* widget = qobject_cast<QWidget*>(watched);
        if (!widget) {
            return QWidget::eventFilter(watched, event);
        }
        auto* row = widget->property("_curveRowWidget").value<QWidget*>();
        if (!row) {
            return QWidget::eventFilter(watched, event);
        }
        const int geoId = row->property("_curveRowId").toInt();
        if (event->type() == QEvent::Enter) {
            if (mCurveHoverRow && mCurveHoverRow != row) {
                mCurveHoverRow->setStyleSheet(QString());
            }
            mCurveHoverRow = row;
            row->setStyleSheet("background-color: #cfe2f5;");
            if (mInternal && mInternal->feature) {
                MOON::FeatureOps::SketcherObjectOf(*mInternal->feature)->setPreselect(geoId);
            }
        }
        else if (mCurveHoverRow == row) {
            row->setStyleSheet(QString());
            mCurveHoverRow = nullptr;
        }
        return QWidget::eventFilter(watched, event);
    }
}
