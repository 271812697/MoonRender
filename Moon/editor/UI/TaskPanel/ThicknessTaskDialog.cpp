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
		/** The parameters of a thickness, read from and written to the ThicknessFeature. */
		struct ThicknessParams
		{
			static ThicknessFeature* As(Feature* p_feature)
			{
				return dynamic_cast<ThicknessFeature*>(p_feature);
			}
			static float Value(Feature* f)
			{
				ThicknessFeature* p = As(f);
				return p != nullptr ? p->thickNessValue : 0.5f;
			}
			static void SetValue(Feature* f, float v)
			{
				if (ThicknessFeature* p = As(f)) {
					p->thickNessValue = v;
				}
			}
			static float Scale(Feature* f)
			{
				ThicknessFeature* p = As(f);
				return p != nullptr ? p->scale : 1.0f;
			}
			static void SetScale(Feature* f, float v)
			{
				if (ThicknessFeature* p = As(f)) {
					p->scale = v;
				}
			}
			static int Mode(Feature* f)
			{
				ThicknessFeature* p = As(f);
				return p != nullptr ? p->mode : 0;
			}
			static void SetMode(Feature* f, int v)
			{
				if (ThicknessFeature* p = As(f)) {
					p->mode = v;
				}
			}
			static int JoinType(Feature* f)
			{
				ThicknessFeature* p = As(f);
				return p != nullptr ? p->joinType : 0;
			}
			static void SetJoinType(Feature* f, int v)
			{
				if (ThicknessFeature* p = As(f)) {
					p->joinType = v;
				}
			}
			static bool Reverse(Feature* f)
			{
				ThicknessFeature* p = As(f);
				return p != nullptr && p->reverse;
			}
			static void SetReverse(Feature* f, bool v)
			{
				if (ThicknessFeature* p = As(f)) {
					p->reverse = v;
				}
			}
			static bool Intersection(Feature* f)
			{
				ThicknessFeature* p = As(f);
				return p != nullptr && p->intersection;
			}
			static void SetIntersection(Feature* f, bool v)
			{
				if (ThicknessFeature* p = As(f)) {
					p->intersection = v;
				}
			}
			static Maths::FVector3 Dir(Feature* f)
			{
				ThicknessFeature* p = As(f);
				return p != nullptr ? Maths::FVector3(p->dir[0], p->dir[1], p->dir[2])
					: Maths::FVector3(0.0f, 0.0f, 1.0f);
			}
			static void SetDir(Feature* f, const Maths::FVector3& v)
			{
				if (ThicknessFeature* p = As(f)) {
					p->dir[0] = v.x;
					p->dir[1] = v.y;
					p->dir[2] = v.z;
				}
			}
			static Maths::FVector3 MidPoint(Feature* f)
			{
				ThicknessFeature* p = As(f);
				return p != nullptr
					? Maths::FVector3(p->midPoint[0], p->midPoint[1], p->midPoint[2])
					: Maths::FVector3(0.0f, 0.0f, 0.0f);
			}
			static void SetMidPoint(Feature* f, const Maths::FVector3& v)
			{
				if (ThicknessFeature* p = As(f)) {
					p->midPoint[0] = v.x;
					p->midPoint[1] = v.y;
					p->midPoint[2] = v.z;
				}
			}
		};

		/// True when a feature in the scene is a thickness.
		bool IsThickness(Feature* p_feature)
		{
			return dynamic_cast<ThicknessFeature*>(p_feature) != nullptr;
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
                Feature* baseFeature = nullptr;
                std::vector<std::string>subValues;
                ViewTool::getSelectedBasedFeature(baseFeature, subValues);
                if (baseFeature) {
					isCreatedFeature = true;
					feature = FeatureOps::Create(
						"ThicknessFeature", "Thickness", "Thickness", 0);
					feature->setBaseFeature(baseFeature);
					feature->setSubValues(subValues);
					self->setFeature(feature);

                    Part::TopoShape baseShape = feature->getBaseTopoShape();
                    Part::TopoShape baseFace = feature->getBaseTopoFaceShape();
                    const Geometry::GeometryResult boxResult
                        = GeometryService::Get().MeasureShape(
                            baseFace.getShape(),
                            Geometry::ShapeMeasureKind::BoxDiagonal);
                    const double boxLen = boxResult.ok ? boxResult.value : 0.0;
                    ThicknessParams::SetScale(feature, static_cast<float>(boxLen * 0.01));
                    ThicknessParams::SetValue(feature, static_cast<float>(boxLen * 0.02));
                    const std::vector<Part::TopoShape> edges = GeometryService::Get()
                        .QueryContinuousEdges(baseShape.getShape(), baseFace.getShape())
                        .shapes;
                    if (!edges.empty()) {
                        Part::TopoShape edge = edges[0];
                        const Geometry::GeometryResult placement
                            = GeometryService::Get().QueryDraggerPlacement(
                                edge.getShape(), baseFace.getShape());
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
		Feature* feature = nullptr;
        AxisTranslationWidget* axisBehaviour = nullptr;
        bool isCreatedFeature = false;
    };

    ThicknessTaskDialog::ThicknessTaskDialog(QWidget* parent, Feature* feature)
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
            FeatureEntity::RemoveFromScene(*mInternal->feature);
            delete mInternal->feature;
        }
    }
    void ThicknessTaskDialog::onWidgetLengthInvoke() {
        ThicknessParams::SetValue(
            mInternal->feature, static_cast<float>(mInternal->axisBehaviour->getLength()));
        mInternal->thickNessProp->updateWidgetValue(
            ThicknessParams::Value(mInternal->feature));
    }
}