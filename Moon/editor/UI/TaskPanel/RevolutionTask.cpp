#include <tracy/Tracy.hpp>
#include "core/FeatureEntity.h"
#include "core/geometry/GeometryService.h"
#include "editor/UI/TaskPanel/RevolutionTask.h"
#include "Widgets/SliderFloatProperty.h"
#include "Widgets/EnumProperty.h"
#include "Widgets/BoolProperty.h"
#include "TopoShape.h"
#include "Sketcher/SketcherObjManager.h"
#include "Sketcher/SketcherObj.h"
#include "core/ViewTool.h"
#include "feature/Feature.h"
#include "feature/FeatureBody.h"
#include "feature/FeatureLinks.h"
#include "feature/FeatureOps.h"
#include "Interactive/Widgets/ArrowRotateWidget.h"

#include <gp_Ax1.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
namespace MOON {
    class RevolutionTask::Internal {
    public:
        Internal(RevolutionTask*s, RevolutionType type)
            :self(s),mType(type)
        {
            auto f=self->getFeature();
            if (f) {
                feature = FeatureOps::IsType(f, "RevolveFeature") ? f : FeatureRef{};
                //faceShape = feature->getProfileFace();
            }
            else
            {  
                Part::TopoShape faceShape;
                isCreatedFeature = true;
                feature = FeatureOps::Create(
                    "RevolveFeature", "Revolve",
                    mType == RevolutionType::ReAdditive ? "Revolve" : "Groove",
                    mType == RevolutionType::ReAdditive ? 0 : 1);
                self->setFeature(feature);
                FeatureRef baseFeature;
                std::vector<std::string>subValues;
                ViewTool::getSelectedBasedFeature(baseFeature, subValues);
                if (baseFeature) {
                    FeatureOps::SetBaseFeature(feature, baseFeature);
                    FeatureOps::SetSubValues(feature, subValues);
                    faceShape = FeatureOps::ProfileFace(feature);
                }
                else
                {
                    // 1. 获取当前激活的草图,
                    FeatureRef sketchFeature = SketcherObjManager::instance().GetLastSketcherFeature();
                    if (sketchFeature) {
                        //2.设置基于最后一个feature
                        FeatureBody::Active()->setBaseFeatureFor(feature);
                        FeatureOps::SetProfile(feature, sketchFeature);
                        // Through the feature, so the pose of the sketch is taken into
                        // account here exactly like it is where the solid is built.
                        faceShape = FeatureOps::ProfileFace(feature);
                    }
                }
                const Geometry::GeometryResult center
                    = GeometryService::Get().TakeResult(
                        GeometryService::Get().QueryProfileCenter(faceShape.getShape()));
                if (center.ok) {
                    // The handle stands at the centre of the profile; the feature's row is
                    // where that is remembered (see FeatureOps::RevolveOrigin).
                    FeatureOps::SetRevolveOrigin(feature, center.point);
                }
            }
            if (feature) {  
                const Maths::FVector3 origin = FeatureOps::RevolveOrigin(feature);
                angle = FeatureOps::RevolveAngle(feature);
                reverse = FeatureOps::RevolveReverse(feature);
                axisType = FeatureOps::RevolveAxisType(feature);
                currentAxis = FeatureOps::RevolveAxis(feature);
                mBehaviour = new ArrowRotateWidget("rotate");
                mBehaviour->setUpOriginPos(origin.x, origin.y, origin.z);
                mBehaviour->setAngle(angle);
                mBehaviour->setImmediateInvoke(false);
                mBehaviour->AddObserver(ArrowRotateEvent::AngleChange, self, &RevolutionTask::onAngleChange);
            }
        }
        void setAxis(const gp_Ax1& ax) {
            currentAxis = ax;
            FeatureOps::SetRevolveAxis(feature, ax);
            gp_Ax1 tempAxis = ax;
            if (reverse) {
                tempAxis.Reverse();
            }
            mBehaviour->setUpRotateAxis(
                tempAxis.Direction().X(), tempAxis.Direction().Y(), tempAxis.Direction().Z());
            mBehaviour->setUpRotateCenter(ax.Location().X(),
                tempAxis.Location().Y(), tempAxis.Location().Z());
            mBehaviour->setAngle(angle);

        }
        bool setSketcherAxis() {
            // 1. 获取当前激活的草图
            SketcherObj* sketchObj = SketcherObjManager::instance().GetCurrentActiveSketcherObj();
            if (sketchObj) {
                Base::Vector3d origin = sketchObj->getPlaneOrigin();
                Base::Vector3d saxis = sketchObj->getPlaneXAxis();
                if (axisType == 1) {
                    saxis = sketchObj->getPlaneYAxis();
                }
                gp_Pnt b(origin.x, origin.y, origin.z);;
                gp_Dir d(saxis.x, saxis.y, saxis.z); 
                setAxis(gp_Ax1(b, d));
                return true;
            }        
            return false;
        }
        void onSelectAny() {
        }
        ~Internal() {
            if (mBehaviour) {
                delete mBehaviour;
            }
        }
    private:
        ArrowRotateWidget* mBehaviour = nullptr;
        SliderFloatProperty* angleProp;
        friend RevolutionTask;
        RevolutionTask* self = nullptr;
        RevolutionType mType;
       
        FeatureRef feature;
        bool isCreatedFeature = false;
        float angle = 0.0f;
        bool reverse = false;
        int axisType = 0;
        gp_Ax1 currentAxis;

    };

    RevolutionTask::RevolutionTask(RevolutionType type,QWidget* parent, FeatureRef feature )
        : ParamTaskDialog(parent),ShapeHelper(feature), mInternal(new Internal(this,type))
    {       
        mInternal->mType = type;
        setGenerateShapeName("RevolutionShape");

        mPreviewOption.isTransparent = true;
        mPreviewOption.isBlend = true;
        mPreviewOption.useDomainColor = false;
        mPreviewOption.g = 0;
        mPreviewOption.b = 0;
        PropertyComponent* p=addGroupParam("Revolve");
        mInternal->angleProp = new SliderFloatProperty("Angle", p);
        mInternal->angleProp->setMinMax(-360,360);

        addParam(mInternal->angleProp);
        EnumProperty* join = new EnumProperty("Axis", p);
        addParam(join);
        BoolProperty* reverse = new BoolProperty("Reverse", p);
        addParam(reverse);
        buildUi();
        initilized = true;
        previewShape();
    }

    RevolutionTask::~RevolutionTask()
    {
        m_pickQuery.Cancel();
        delete mInternal;
    }

    QVariant RevolutionTask::getParamValue(const QString& propertyName)
    {
        if (propertyName == "Revolve:Angle") {
            return QVariant::fromValue(FeatureOps::RevolveAngle(mInternal->feature));
        }
        else if (propertyName == "Revolve:Axis") {
            QList<QString>list = {"Sketch X", "Sketch Y" ,"Select Edge"  };
            return QVariant::fromValue(list);
        }
       
        else if (propertyName == "Revolve:Reverse") {
            return QVariant::fromValue(FeatureOps::RevolveReverse(mInternal->feature));
        }
        return QVariant();
    }

    void RevolutionTask::setParamValue(const QString& propertyName, const QVariant& value)
    {
        ZoneScoped;
        bool updatePreView = false;
        if (propertyName == "Revolve:Angle") {
            const float angle = value.toFloat();
            FeatureOps::SetRevolveAngle(mInternal->feature, angle);
            mInternal->angle = angle;
            mInternal->mBehaviour->setAngle(angle);
            updatePreView = true;
        }
        else if (propertyName == "Revolve:Axis") {
            const int axisType = value.value<int>();
            FeatureOps::SetRevolveAxisType(mInternal->feature, axisType);
            mInternal->axisType = axisType;
            if (axisType != 2) {
                if (mInternal->setSketcherAxis()) {
                    updatePreView = true;
                }
            }
            else
            {
                mInternal->setAxis(mInternal->currentAxis);
                updatePreView = true;
            }
        }
        else if (propertyName == "Revolve:Reverse") {
            const bool reverse = value.toBool();
            FeatureOps::SetRevolveReverse(mInternal->feature, reverse);
            mInternal->reverse = reverse;
            mInternal->setAxis(mInternal->currentAxis);
            updatePreView = true;
        }
        if (updatePreView&&initilized) {
            previewShape();
        }
    }


    void RevolutionTask::clickOk()
    {
        generateFinalShape();
    }
    void RevolutionTask::clickApply()
    {
    }
    void RevolutionTask::clickCancel()
    {
        clearPreviewShape();
        if (mInternal->isCreatedFeature) {
            // The feature model is owned by the backend FeatureStore; Destroy sends the
            // DestroyFeature command after detaching the scene/body rows.
            FeatureEntity::Destroy(mInternal->feature);
            mInternal->feature = nullptr;
        }
    }
    void RevolutionTask::onSelectEdge(const PickReference& p_edge)
    {
        ZoneScoped;
        if (mInternal->axisType != 2 || !p_edge.isValid() || !p_edge.owner) {
            return;
        }
        const Geometry::GeometryResultHandle query
            = GeometryService::Get().QueryFeatureReference(
                p_edge.owner.GetGeometryHandle(), p_edge.reference,
                Geometry::SubShapeQueryKind::CurveAxis);
        m_pickQuery.WhenReady(query, [this](AsyncGeometryResult p_async) {
            if (!p_async.ok || !p_async.result.ok || mInternal->axisType != 2) {
                return;
            }
            const Geometry::GeometryResult& result = p_async.result;
            mInternal->setAxis(gp_Ax1(
                gp_Pnt(result.point.x, result.point.y, result.point.z),
                gp_Dir(result.direction.x, result.direction.y, result.direction.z)));
            previewShape();
        });
    }
    void RevolutionTask::onAngleChange()
    {
        ZoneScoped;
        const float angle
            = static_cast<float>(mInternal->mBehaviour->getAngle());
        FeatureOps::SetRevolveAngle(mInternal->feature, angle);
        mInternal->angle = angle;
        mInternal->angleProp->updateWidgetValue(angle);
    }
}
