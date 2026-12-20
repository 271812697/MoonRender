#include <tracy/Tracy.hpp>
#include "core/FeatureEntity.h"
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

#include <gp_Vec.hxx>
#include <gp_Dir.hxx>

#include <BRepAdaptor_Curve.hxx>
#include <TopoDS.hxx>
#include <GProp_GProps.hxx>
#include <BRepGProp.hxx>
namespace MOON {
    class RevolutionTask::Internal {
    public:
        Internal(RevolutionTask*s, RevolutionType type)
            :self(s),mType(type)
        {
            auto f=self->getFeature();
            if (f) {
                feature = FeatureOps::IsType(*f, "RevolveFeature") ? f : nullptr;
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
                Feature* baseFeature = nullptr;
                std::vector<std::string>subValues;
                ViewTool::getSelectedBasedFeature(baseFeature, subValues);
                if (baseFeature) {
                    feature->setBaseFeature(baseFeature);
                    feature->setSubValues(subValues);
                    faceShape = FeatureOps::ProfileFace(*feature);
                }
                else
                {
                    // 1. 获取当前激活的草图,
                    auto* sketchFeature = SketcherObjManager::instance().GetLastSketcherFeature();
                    if (sketchFeature) {
                        //2.设置基于最后一个feature
                        FeatureBody::Active()->setBaseFeatureFor(feature);
                        FeatureOps::SetProfile(*feature, sketchFeature);
                        // Through the feature, so the pose of the sketch is taken into
                        // account here exactly like it is where the solid is built.
                        faceShape = FeatureOps::ProfileFace(*feature);
                    }
                }
                Part::TopoShape tempShape = faceShape.makeElementFace(nullptr, "Part::FaceMakerCheese");
                GProp_GProps props;
                BRepGProp::SurfaceProperties(tempShape.getSubTopoShape(TopAbs_FACE, 1).getShape(), props);
                gp_Pnt cog = props.CentreOfMass();
                // The handle stands at the centre of the profile; the feature's row is
                // where that is remembered (see FeatureOps::RevolveOrigin).
                FeatureOps::SetRevolveOrigin(*feature, Maths::FVector3(
                    static_cast<float>(cog.X()),
                    static_cast<float>(cog.Y()),
                    static_cast<float>(cog.Z())));
            }
            if (feature) {  
                const Maths::FVector3 origin = FeatureOps::RevolveOrigin(*feature);
                mBehaviour = new ArrowRotateWidget("rotate");
                mBehaviour->setUpOriginPos(origin.x, origin.y, origin.z);
                mBehaviour->setAngle(FeatureOps::RevolveAngle(*feature));
                mBehaviour->setImmediateInvoke(false);
                mBehaviour->AddObserver(ArrowRotateEvent::AngleChange, self, &RevolutionTask::onAngleChange);
            }
        }
        void setAxis(const gp_Ax1& ax) {
            FeatureOps::SetRevolveAxis(*feature, ax);
            gp_Ax1 tempAxis = FeatureOps::RevolveAxis(*feature);
            if (FeatureOps::RevolveReverse(*feature)) {
                tempAxis.Reverse();
            }
            mBehaviour->setUpRotateAxis(
                tempAxis.Direction().X(), tempAxis.Direction().Y(), tempAxis.Direction().Z());
            mBehaviour->setUpRotateCenter(ax.Location().X(),
                tempAxis.Location().Y(), tempAxis.Location().Z());
            mBehaviour->setAngle(FeatureOps::RevolveAngle(*feature));

        }
        bool setSketcherAxis() {
            // 1. 获取当前激活的草图
            SketcherObj* sketchObj = SketcherObjManager::instance().GetCurrentActiveSketcherObj();
            if (sketchObj) {
                Base::Vector3d origin = sketchObj->getPlaneOrigin();
                Base::Vector3d saxis = sketchObj->getPlaneXAxis();
                if (FeatureOps::RevolveAxisType(*feature) == 1) {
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
       
        Feature* feature=nullptr;
        bool isCreatedFeature = false;

    };

    RevolutionTask::RevolutionTask(RevolutionType type,QWidget* parent, Feature* feature )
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
        delete mInternal;
    }

    QVariant RevolutionTask::getParamValue(const QString& propertyName)
    {
        if (propertyName == "Revolve:Angle") {
            return QVariant::fromValue(FeatureOps::RevolveAngle(*mInternal->feature));
        }
        else if (propertyName == "Revolve:Axis") {
            QList<QString>list = {"Sketch X", "Sketch Y" ,"Select Edge"  };
            return QVariant::fromValue(list);
        }
       
        else if (propertyName == "Revolve:Reverse") {
            return QVariant::fromValue(FeatureOps::RevolveReverse(*mInternal->feature));
        }
        return QVariant();
    }

    void RevolutionTask::setParamValue(const QString& propertyName, const QVariant& value)
    {
        ZoneScoped;
        bool updatePreView = false;
        if (propertyName == "Revolve:Angle") {
            FeatureOps::SetRevolveAngle(*mInternal->feature, value.toFloat());
            mInternal->mBehaviour->setAngle(
                FeatureOps::RevolveAngle(*mInternal->feature));
            updatePreView = true;
        }
        else if (propertyName == "Revolve:Axis") {
            FeatureOps::SetRevolveAxisType(*mInternal->feature, value.value<int>());
            if (FeatureOps::RevolveAxisType(*mInternal->feature) != 2) {
                if (mInternal->setSketcherAxis()) {
                    updatePreView = true;
                }
            }
            else
            {
                mInternal->setAxis(FeatureOps::RevolveAxis(*mInternal->feature));
                updatePreView = true;
            }
        }
        else if (propertyName == "Revolve:Reverse") {
            FeatureOps::SetRevolveReverse(*mInternal->feature, value.toBool());
			mInternal->setAxis(FeatureOps::RevolveAxis(*mInternal->feature));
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
            FeatureEntity::RemoveFromScene(*mInternal->feature);
            delete mInternal->feature;
        }
    }
    void RevolutionTask::onSelectEdge(const std::vector<Part::TopoShape>& edge)
    {  
        ZoneScoped;
        if (FeatureOps::RevolveAxisType(*mInternal->feature) == 2) {
            TopoDS_Edge refEdge = TopoDS::Edge(edge[1].getShape());
            BRepAdaptor_Curve adapt(refEdge);
            gp_Pnt b;
            gp_Dir d;
            GeomAbs_CurveType curveType = adapt.GetType();
            if (curveType == GeomAbs_Line) {
                b = adapt.Line().Location();
                d = adapt.Line().Direction();
            }
            else if (curveType == GeomAbs_Circle) {
                b = adapt.Circle().Location();
                d = adapt.Circle().Axis().Direction();
            }
            else
            {
                double middle = adapt.FirstParameter() + adapt.LastParameter();
                gp_Vec v;
                adapt.D1(middle, b, v);
                d = v;
            }
            mInternal->setAxis(gp_Ax1(b, d));
            previewShape();
        }
    }
    void RevolutionTask::onAngleChange()
    {
        ZoneScoped;
        FeatureOps::SetRevolveAngle(*mInternal->feature,
            static_cast<float>(mInternal->mBehaviour->getAngle()));
        mInternal->angleProp->updateWidgetValue(
            FeatureOps::RevolveAngle(*mInternal->feature));
    }
}
