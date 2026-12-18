#include "editor/UI/TaskPanel/ThicknessTaskDialog.h"
#include "core/FeatureEntity.h"
#include "core/geometry/GeometryService.h"
#include "Widgets/SliderFloatProperty.h"
#include "Widgets/EnumProperty.h"
#include "Widgets/BoolProperty.h"
#include "TopoShape.h"
#include "core/ViewTool.h"
#include "Interactive/Widgets/AxisTranslationWidget.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
#include "feature/FeatureType.h"
#include "feature/ThicknessFeature.h"
namespace MOON {
	namespace
	{
		/** The parameters of a thickness, read and written through the FeatureOps commands. */
		struct ThicknessParams
		{
			static float Value(FeatureRef f) { return FeatureOps::ThicknessValue(f); }
			static void SetValue(FeatureRef f, float v) { FeatureOps::SetThicknessValue(f, v); }
			static float Scale(FeatureRef f) { return FeatureOps::ThicknessScale(f); }
			static void SetScale(FeatureRef f, float v) { FeatureOps::SetThicknessScale(f, v); }
			static int Mode(FeatureRef f) { return FeatureOps::ThicknessMode(f); }
			static void SetMode(FeatureRef f, int v) { FeatureOps::SetThicknessMode(f, v); }
			static int JoinType(FeatureRef f) { return FeatureOps::ThicknessJoinType(f); }
			static void SetJoinType(FeatureRef f, int v) { FeatureOps::SetThicknessJoinType(f, v); }
			static bool Reverse(FeatureRef f) { return FeatureOps::ThicknessReverse(f); }
			static void SetReverse(FeatureRef f, bool v) { FeatureOps::SetThicknessReverse(f, v); }
			static bool Intersection(FeatureRef f) { return FeatureOps::ThicknessIntersection(f); }
			static void SetIntersection(FeatureRef f, bool v)
			{
				FeatureOps::SetThicknessIntersection(f, v);
			}
			static Maths::FVector3 Dir(FeatureRef f) { return FeatureOps::ThicknessDir(f); }
			static void SetDir(FeatureRef f, const Maths::FVector3& v)
			{
				FeatureOps::SetThicknessDir(f, v);
			}
			static Maths::FVector3 MidPoint(FeatureRef f)
			{
				return FeatureOps::ThicknessMidPoint(f);
			}
			static void SetMidPoint(FeatureRef f, const Maths::FVector3& v)
			{
				FeatureOps::SetThicknessMidPoint(f, v);
			}
		};

		/// True when a feature in the scene is a thickness.
		bool IsThickness(FeatureRef p_feature)
		{
			return static_cast<bool>(p_feature)
				&& FeatureOps::IsType(p_feature, "ThicknessFeature");
		}
	}

    class ThicknessTaskDialog::Internal {
    public:
        Internal(ThicknessTaskDialog*s):self(s){
            auto f = self->getFeature();
			if (f) {
				feature = IsThickness(f) ? f : nullptr;
            }
            else
            {
                FeatureRef baseFeature;
                std::vector<std::string>subValues;
                ViewTool::getSelectedBasedFeature(baseFeature, subValues);
                if (baseFeature) {
					isCreatedFeature = true;
					feature = FeatureOps::Create(
						"ThicknessFeature", "Thickness", "Thickness", 0);
					FeatureOps::SetBaseFeature(feature, baseFeature);
					FeatureOps::SetSubValues(feature, subValues);
					self->setFeature(feature);

                    Part::TopoShape baseShape = FeatureOps::BaseWorldShape(feature);
                    Part::TopoShape baseFace = FeatureOps::BaseTopoFaceShape(feature);
                    const Geometry::GeometryResult boxResult
                        = GeometryService::Get().TakeResult(
                            GeometryService::Get().MeasureShape(
                                baseFace.getShape(),
                                Geometry::ShapeMeasureKind::BoxDiagonal));
                    const double boxLen = boxResult.ok ? boxResult.value : 0.0;
                    ThicknessParams::SetScale(feature, static_cast<float>(boxLen * 0.01));
                    ThicknessParams::SetValue(feature, static_cast<float>(boxLen * 0.02));
                    const std::vector<Part::TopoShape> edges = GeometryService::Get()
                        .TakeResult(GeometryService::Get().QueryContinuousEdges(
                            baseShape.getShape(), baseFace.getShape()))
                        .shapes;
                    if (!edges.empty()) {
                        Part::TopoShape edge = edges[0];
                        const Geometry::GeometryResult placement
                            = GeometryService::Get().TakeResult(
                                GeometryService::Get().QueryDraggerPlacement(
                                    edge.getShape(), baseFace.getShape()));
                        if (placement.ok) {
                            // The handle stands on the face that was picked and points the way the
                            // thickness opens; the feature's row is where that is remembered, so a
                            // reopened document puts the same handle back.
                            ThicknessParams::SetDir(feature, Maths::FVector3(
                                static_cast<float>(-placement.direction.x),
                                static_cast<float>(-placement.direction.y),
                                static_cast<float>(-placement.direction.z)));
                            ThicknessParams::SetMidPoint(feature, Maths::FVector3(
                                static_cast<float>(placement.point.x),
                                static_cast<float>(placement.point.y),
                                static_cast<float>(placement.point.z)));
                        }
                    }
                }
            }
            if (feature) {  
       
                // Read once: the panel builds its handle from these.
                const Maths::FVector3 midPoint = ThicknessParams::MidPoint(feature);
                const Maths::FVector3 dir = ThicknessParams::Dir(feature);
                //axisBehaviour->setImmediateInvoke(false);
                axisBehaviour = new AxisTranslationWidget("thickness");
                axisBehaviour->setUpOrigin(midPoint.x, midPoint.y, midPoint.z);
                if (ThicknessParams::Reverse(feature)) {
                    axisBehaviour->setUpDir(-dir.x, -dir.y, -dir.z);
                }
                else {
                    axisBehaviour->setUpDir(dir.x, dir.y, dir.z);
                }
                axisBehaviour->setLength(ThicknessParams::Value(feature));
                axisBehaviour->AddObserver(AxisTranslationEvent::LengthChange, self, &ThicknessTaskDialog::onWidgetLengthInvoke);
                axisBehaviour->setUpScale(ThicknessParams::Scale(feature));
            }
        }
        ~Internal() {
            if (axisBehaviour) {
                delete axisBehaviour;
            }
        }
    private:
        SliderFloatProperty* thickNessProp;
        friend ThicknessTaskDialog;
        ThicknessTaskDialog* self = nullptr;
		FeatureRef feature;
        AxisTranslationWidget* axisBehaviour = nullptr;
        bool isCreatedFeature = false;
    };

    ThicknessTaskDialog::ThicknessTaskDialog(QWidget* parent, FeatureRef feature)
        : ParamTaskDialog(parent),ShapeHelper(feature), mInternal(new Internal(this))
    {
        setGenerateShapeName("ThickShape");
        PropertyComponent* p=addGroupParam("Thickness");
        mInternal->thickNessProp = new SliderFloatProperty("Thickness value", p);
        mInternal->thickNessProp->setMinMax(0.1,10);
        addParam(mInternal->thickNessProp);
        EnumProperty* mode=new EnumProperty("Mode", p);
        addParam(mode);
        EnumProperty* join = new EnumProperty("Join Type", p);
        addParam(join);
        BoolProperty* intersection = new BoolProperty("Intersection", p);
        addParam(intersection);
        BoolProperty* reverse=new BoolProperty("Reverse", p);
        addParam(reverse);
        buildUi();
    }

    ThicknessTaskDialog::~ThicknessTaskDialog()
    {
        delete mInternal;
    }

    QVariant ThicknessTaskDialog::getParamValue(const QString& propertyName)
    {
        if (propertyName == "Thickness:Thickness value") {
            return QVariant::fromValue(ThicknessParams::Value(mInternal->feature));
        }
        else if (propertyName == "Thickness:Mode") {
            QList<QString>list = { "Skin", "Pipe", "RectoVerso" };
            return QVariant::fromValue(list);
        }
        else if (propertyName == "Thickness:Join Type") {
            QList<QString>list = { "Arc", "Intersection" };
            return QVariant::fromValue(list);
        }
        else if (propertyName == "Thickness:Reverse") {
            return QVariant::fromValue(ThicknessParams::Reverse(mInternal->feature));
        }
        else if (propertyName == "Thickness:Intersection") {
            return QVariant::fromValue(ThicknessParams::Intersection(mInternal->feature));
        }
        return QVariant();
    }

    void ThicknessTaskDialog::setParamValue(const QString& propertyName, const QVariant& value)
    {
        bool updatePreView = false;
        if (propertyName == "Thickness:Thickness value") {
            ThicknessParams::SetValue(mInternal->feature, value.toFloat());
            if (mInternal->axisBehaviour) {
                mInternal->axisBehaviour->setLength(ThicknessParams::Value(mInternal->feature));
                updatePreView = true;
            }

        }
        else if (propertyName == "Thickness:Mode") {
            ThicknessParams::SetMode(mInternal->feature, value.value<int>());
            if (mInternal->axisBehaviour) {
                updatePreView = true;
            }

        }
        else if (propertyName == "Thickness:Join Type") {
            ThicknessParams::SetJoinType(mInternal->feature, value.value<int>());
            if (mInternal->axisBehaviour) {
                 updatePreView = true;
            }
        }
        else if (propertyName == "Thickness:Reverse") {
            ThicknessParams::SetReverse(mInternal->feature, value.value<bool>());
            if (mInternal->axisBehaviour) {
                const Maths::FVector3 dir = ThicknessParams::Dir(mInternal->feature);
                if (ThicknessParams::Reverse(mInternal->feature)) {
                    mInternal->axisBehaviour->setUpDir(-dir.x, -dir.y, -dir.z);
                }
                else {
                    mInternal->axisBehaviour->setUpDir(dir.x, dir.y, dir.z);
                }
                mInternal->axisBehaviour->setLength(ThicknessParams::Value(mInternal->feature));
                updatePreView = true;
            }
        }
        else if (propertyName == "Thickness:Intersection") {
            ThicknessParams::SetIntersection(mInternal->feature, value.value<bool>());
            if (mInternal->axisBehaviour) {
                updatePreView = true;
            }
        }
        if (updatePreView) {
            previewShape();
        }
    }


    void ThicknessTaskDialog::clickOk()
    {
        generateFinalShape();
    }
    void ThicknessTaskDialog::clickApply()
    {
    }
    void ThicknessTaskDialog::clickCancel()
    {
        clearPreviewShape();
        if (mInternal->isCreatedFeature) {
            // The feature model is owned by the backend FeatureStore; Destroy sends the
            // DestroyFeature command after detaching the scene/body rows.
            FeatureEntity::Destroy(mInternal->feature);
            mInternal->feature = nullptr;
        }
    }
    void ThicknessTaskDialog::onWidgetLengthInvoke() {
        ThicknessParams::SetValue(
            mInternal->feature, static_cast<float>(mInternal->axisBehaviour->getLength()));
        mInternal->thickNessProp->updateWidgetValue(
            ThicknessParams::Value(mInternal->feature));
    }
}
