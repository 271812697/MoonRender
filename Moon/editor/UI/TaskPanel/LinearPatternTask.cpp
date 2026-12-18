#include "editor/UI/TaskPanel/LinearPatternTask.h"
#include "core/FeatureEntity.h"
#include "core/geometry/GeometryService.h"
#include "feature/Feature.h"
#include "feature/FeatureBody.h"
#include "feature/FeatureLinks.h"
#include "feature/FeatureOps.h"
#include "Sketcher/SketcherObjManager.h"
#include "TopoShape.h"
#include "core/ViewTool.h"
#include "core/log.h"
#include "Widgets/SliderFloatProperty.h"
#include "Widgets/SliderIntProperty.h"
#include "Widgets/EnumProperty.h"
#include "Widgets/BoolProperty.h"
#include "editor/UI/TaskPanel/OriginalsList.h"
#include "editor/UI/PropertyPanel/Collapsiblegroupboxwidget.h"

#include <Standard_Failure.hxx>
#include <gp_Dir.hxx>

#include <algorithm>
#include <exception>

namespace MOON {
    namespace
    {
        // What the panel offers for the pattern.
        constexpr int kMaxOccurrences = 48;
        constexpr float kMaxLength = 1000.0f;
    }

    class LinearPatternTask::Internal {
    public:
        Internal(LinearPatternTask* pad, TransformMode type) :self(pad), linearType(type) {
            auto f = self->getFeature();
            if (f) {
                feature = FeatureOps::IsType(f, "LinearPatternFeature") ? f : FeatureRef{};
                return;
            }

            feature = FeatureOps::Create(
                "LinearPatternFeature", "LinearPattern", "LinearPattern", 0);
            FeatureOps::SetLinearMode(feature, static_cast<int>(linearType));
            self->setFeature(feature);
            isCreateFeature = true;

            // The whole mode patterns the shape of the last feature of the body, so a
            // selection is only needed to say which body that is; what is picked
            // inside it matters for the directions alone.
            FeatureRef baseFeature;
            std::vector<std::string>subValues;
            ViewTool::getSelectedBasedFeature(baseFeature, subValues);
            if (baseFeature) {
                FeatureOps::SetBaseFeature(feature, baseFeature);
                FeatureOps::SetSubValues(feature, subValues);
            }
            else {
                FeatureBody::Active()->setBaseFeatureFor(feature);
            }

            // Moving along the axes of the sketch the body was built from is the
            // common case, so both directions start there.
            SketcherObjManager::instance().ApplySketchDirection(
                feature, 1, FeatureOps::LinearDirectionType(feature));
            SketcherObjManager::instance().ApplySketchDirection(
                feature, 2, FeatureOps::LinearDirectionType2(feature));
            // The default original is the shape below, when the panel opened in the
            // "feature" mode with nothing picked yet.
            std::vector<FeatureRef> originals = MOON::GetOriginals(feature);
            AddBaseFeatureAsDefaultOriginal(
                feature, FeatureOps::LinearMode(feature), originals);
            MOON::SetOriginals(feature, originals);
        }
        ~Internal() {
        }

    private:
        /** True when the pattern takes material away rather than adding it: a pocket,
         * a groove or a fillet that cut into the shape. */
        bool isSubtractivePattern() const
        {
            if (!feature
                || FeatureOps::LinearMode(feature) != static_cast<int>(TransformMode::Feature)) {
                return false;
            }
            for (FeatureRef original : MOON::GetOriginals(feature)) {
                if (original && FeatureOps::IsToolSubtractive(original)) {
                    return true;
                }
            }
            return false;
        }

        LinearPatternTask* self;
        TransformMode linearType;
        friend LinearPatternTask;
        bool isCreateFeature = false;
        FeatureRef feature;
        EnumProperty* modeProp = nullptr;
        EnumProperty* directionProp = nullptr;
        EnumProperty* dimensionProp = nullptr;
        SliderFloatProperty* lengthProp = nullptr;
        SliderIntProperty* occurrencesProp = nullptr;
        BoolProperty* reverseProp = nullptr;
        EnumProperty* directionProp2 = nullptr;
        EnumProperty* dimensionProp2 = nullptr;
        SliderFloatProperty* lengthProp2 = nullptr;
        SliderIntProperty* occurrencesProp2 = nullptr;
        BoolProperty* reverseProp2 = nullptr;
        /** The direction a pick belongs to, which is the one the user touched last:
         * with both directions set to "Select Edge" there is nothing else to tell
         * them apart. */
        int pickedDirection = 1;
    };
    LinearPatternTask::LinearPatternTask(QWidget* parent, TransformMode type, FeatureRef feature)
        : ParamTaskDialog(parent), ShapeHelper(feature), mInternal(new Internal(this, type))
    {
        setGenerateShapeName("LinearShape");

        mPreviewOption.isTransparent = false;
        mPreviewOption.isBlend = true;
        mPreviewOption.useDomainColor = false;
        mPreviewOption.g = 0.0f;
        mPreviewOption.b = 0.0f;

        FeatureRef pattern = mInternal->feature;
        PropertyComponent* top = addGroupParam("Linear");
        mInternal->modeProp = new EnumProperty("Pattern Type", top);
        mInternal->modeProp->setInitIndex(pattern ? FeatureOps::LinearMode(pattern) : 0);
        addParam(mInternal->modeProp);

        PropertyComponent* first = addGroupParam("Direction 1");
        mInternal->directionProp = new EnumProperty("Direction", first);
        mInternal->directionProp->setInitIndex(
            pattern ? FeatureOps::LinearDirectionType(pattern)
                    : FeatureOps::LinearDirectionSketchX);
        addParam(mInternal->directionProp);
        mInternal->dimensionProp = new EnumProperty("Mode", first);
        mInternal->dimensionProp->setInitIndex(
            pattern ? FeatureOps::LinearDimensionMode(pattern)
                : FeatureOps::LinearDimensionExtent);
        addParam(mInternal->dimensionProp);
        mInternal->lengthProp = new SliderFloatProperty("Length", first);
        mInternal->lengthProp->setMinMax(0.01f, kMaxLength);
        mInternal->lengthProp->setStep(0.5f);
        addParam(mInternal->lengthProp);
        mInternal->occurrencesProp = new SliderIntProperty("Occurrences", first);
        mInternal->occurrencesProp->setMinMax(1, kMaxOccurrences);
        addParam(mInternal->occurrencesProp);
        mInternal->reverseProp = new BoolProperty("Reverse", first);
        addParam(mInternal->reverseProp);

        PropertyComponent* second = addGroupParam("Direction 2");
        mInternal->directionProp2 = new EnumProperty("Direction", second);
        mInternal->directionProp2->setInitIndex(
            pattern ? FeatureOps::LinearDirectionType2(pattern)
                    : FeatureOps::LinearDirectionSketchY);
        addParam(mInternal->directionProp2);
        mInternal->dimensionProp2 = new EnumProperty("Mode", second);
        mInternal->dimensionProp2->setInitIndex(
            pattern ? FeatureOps::LinearDimensionMode2(pattern)
                : FeatureOps::LinearDimensionExtent);
        addParam(mInternal->dimensionProp2);
        mInternal->lengthProp2 = new SliderFloatProperty("Length", second);
        mInternal->lengthProp2->setMinMax(0.01f, kMaxLength);
        mInternal->lengthProp2->setStep(0.5f);
        addParam(mInternal->lengthProp2);
        mInternal->occurrencesProp2 = new SliderIntProperty("Occurrences", second);
        mInternal->occurrencesProp2->setMinMax(1, kMaxOccurrences);
        addParam(mInternal->occurrencesProp2);
        mInternal->reverseProp2 = new BoolProperty("Reverse", second);
        addParam(mInternal->reverseProp2);

        // The features the pattern works on when it runs in its "feature" mode.
        addGroupParam("Originals");

        buildUi();
        if (pattern) {
            const auto it = groupToIndex.find("Originals");
            if (it != groupToIndex.end()) {
                auto* group = m_comps[it->second].first;
                group->setCollapsed(false);
                group->addSubWidget(new OriginalsList(
                    pattern,
                    // The list is a link in a row (RepeatData): the widget reads and
                    // writes it through the feature, which keeps that row in step.
                    [pattern]() { return MOON::GetOriginals(pattern); },
                    [pattern](const std::vector<FeatureRef>& p_originals) {
                        MOON::SetOriginals(pattern, p_originals);
                    },
                    [this]() { refreshPreview(); },
                    this));
            }
        }
        refreshPreview();
    }
    void LinearPatternTask::refreshPreview()
    {
        // A pattern that takes material away - a hole, a groove - happens inside the
        // shape below it, so its preview is drawn the way the pocket draws: blended,
        // without a depth test, and the body cannot hide it. A pattern that adds
        // material keeps the transparent preview.
        const bool subtractive = mInternal->isSubtractivePattern();
        mPreviewOption.isTransparent = !subtractive;
        mPreviewOption.isBlend = true;
        previewShape();
    }
    QVariant LinearPatternTask::getParamValue(const QString& propertyName)
    {
        if (mInternal->feature == nullptr) {
            return QVariant();
        }
        QList<QString>directions = {
            "Sketch X", "Sketch Y", "Sketch Normal", "Select Edge/Face" };
        QList<QString>dimensions = { "Extent", "Spacing" };

        if (propertyName == "Linear:Pattern Type") {
            QList<QString>list = { "Whole", "Feature" };
            return QVariant::fromValue(list);
        }
        else if (propertyName == "Direction 1:Direction") {
            return QVariant::fromValue(directions);
        }
        else if (propertyName == "Direction 1:Mode") {
            return QVariant::fromValue(dimensions);
        }
        else if (propertyName == "Direction 1:Length") {
            return QVariant::fromValue(FeatureOps::LinearLength(mInternal->feature));
        }
        else if (propertyName == "Direction 1:Occurrences") {
            return QVariant::fromValue(FeatureOps::LinearOccurrences(mInternal->feature));
        }
        else if (propertyName == "Direction 1:Reverse") {
            return QVariant::fromValue(FeatureOps::LinearReverse(mInternal->feature));
        }
        else if (propertyName == "Direction 2:Direction") {
            return QVariant::fromValue(directions);
        }
        else if (propertyName == "Direction 2:Mode") {
            return QVariant::fromValue(dimensions);
        }
        else if (propertyName == "Direction 2:Length") {
            return QVariant::fromValue(FeatureOps::LinearLength2(mInternal->feature));
        }
        else if (propertyName == "Direction 2:Occurrences") {
            return QVariant::fromValue(FeatureOps::LinearOccurrences2(mInternal->feature));
        }
        else if (propertyName == "Direction 2:Reverse") {
            return QVariant::fromValue(FeatureOps::LinearReverse2(mInternal->feature));
        }
        return QVariant();
    }

    void LinearPatternTask::setParamValue(const QString& propertyName, const QVariant& value)
    {
        FeatureRef feature = mInternal->feature;
        if (feature == nullptr) {
            return;
        }

        bool updatePreView = false;
        if (propertyName == "Linear:Pattern Type") {
            FeatureOps::SetLinearMode(feature, value.value<int>());
            updatePreView = true;
        }
        else if (propertyName == "Direction 1:Direction") {
            const int directionType = value.value<int>();
            FeatureOps::SetLinearDirectionType(feature, directionType);
            mInternal->pickedDirection = 1;
            if (directionType != FeatureOps::LinearDirectionPickedEdge
                && !SketcherObjManager::instance().ApplySketchDirection(
                    feature, 1, directionType)) {
                CORE_WARN(
                    "[LinearPattern] {0}: there is no sketch below it to take the first "
                    "direction from, pick an edge instead",
                    FeatureOps::FeatureName(feature));
            }
            updatePreView = true;
        }
        else if (propertyName == "Direction 1:Mode") {
            FeatureOps::SetLinearDimensionMode(feature, value.value<int>());
            updatePreView = true;
        }
        else if (propertyName == "Direction 1:Length") {
            FeatureOps::SetLinearLength(feature, value.toFloat());
            updatePreView = true;
        }
        else if (propertyName == "Direction 1:Occurrences") {
            FeatureOps::SetLinearOccurrences(feature, std::max(value.toInt(), 1));
            updatePreView = true;
        }
        else if (propertyName == "Direction 1:Reverse") {
            FeatureOps::SetLinearReverse(feature, value.toBool());
            updatePreView = true;
        }
        else if (propertyName == "Direction 2:Direction") {
            const int directionType = value.value<int>();
            FeatureOps::SetLinearDirectionType2(feature, directionType);
            mInternal->pickedDirection = 2;
            if (directionType != FeatureOps::LinearDirectionPickedEdge
                && !SketcherObjManager::instance().ApplySketchDirection(
                    feature, 2, directionType)) {
                CORE_WARN(
                    "[LinearPattern] {0}: there is no sketch below it to take the second "
                    "direction from, pick an edge instead",
                    FeatureOps::FeatureName(feature));
            }
            updatePreView = true;
        }
        else if (propertyName == "Direction 2:Mode") {
            FeatureOps::SetLinearDimensionMode2(feature, value.value<int>());
            updatePreView = true;
        }
        else if (propertyName == "Direction 2:Length") {
            FeatureOps::SetLinearLength2(feature, value.toFloat());
            updatePreView = true;
        }
        else if (propertyName == "Direction 2:Occurrences") {
            FeatureOps::SetLinearOccurrences2(feature, std::max(value.toInt(), 1));
            updatePreView = true;
        }
        else if (propertyName == "Direction 2:Reverse") {
            FeatureOps::SetLinearReverse2(feature, value.toBool());
            updatePreView = true;
        }

        if (updatePreView && hasInitUi) {
            refreshPreview();
        }
    }
    LinearPatternTask::~LinearPatternTask()
    {
        delete mInternal;
    }
    void LinearPatternTask::clickOk()
    {
        generateFinalShape();
    }
    void LinearPatternTask::clickApply()
    {
    }
    void LinearPatternTask::clickCancel()
    {
        clearPreviewShape();
        if (mInternal->isCreateFeature && mInternal->feature) {
            // The feature model is owned by the backend FeatureStore; Destroy sends the
            // DestroyFeature command after detaching the scene/body rows.
            FeatureEntity::Destroy(mInternal->feature);
            mInternal->feature = nullptr;
        }
    }
    void LinearPatternTask::onSelectEdge(const PickReference& p_edge)
    {
        const FeatureRef feature = mInternal->feature;
        if (feature == nullptr || !p_edge.isValid() || !p_edge.owner) {
            return;
        }
        const Geometry::GeometryResultHandle query
            = GeometryService::Get().QueryFeatureReference(
                p_edge.owner.GetGeometryHandle(), p_edge.reference,
                Geometry::SubShapeQueryKind::CurveAxis);
        const FeatureRef taskFeature = feature;
        m_pickQuery.WhenReady(query, [this, taskFeature](AsyncGeometryResult p_async) {
            if (!p_async.ok) {
                CORE_ERROR(
                    "[LinearPattern] {0}: {1}",
                    FeatureOps::FeatureName(taskFeature), p_async.error);
                return;
            }
            const Geometry::GeometryResult& result = p_async.result;
            if (!result.ok
                || result.curveKind != static_cast<int32_t>(Geometry::CurveKind::Line)) {
                CORE_WARN(
                    "[LinearPattern] {0}: the direction edge must be a straight line",
                    FeatureOps::FeatureName(taskFeature));
                return;
            }
            applyPickedDirection(result.direction);
        });
    }
    void LinearPatternTask::onSelectFace(const PickReference& p_face)
    {
        const FeatureRef feature = mInternal->feature;
        if (feature == nullptr || !p_face.isValid() || !p_face.owner) {
            return;
        }
        const Geometry::GeometryResultHandle query
            = GeometryService::Get().QueryFeatureReference(
                p_face.owner.GetGeometryHandle(), p_face.reference,
                Geometry::SubShapeQueryKind::FacePlane);
        const FeatureRef taskFeature = feature;
        m_pickQuery.WhenReady(query, [this, taskFeature](AsyncGeometryResult p_async) {
            if (!p_async.ok) {
                CORE_ERROR(
                    "[LinearPattern] {0}: {1}",
                    FeatureOps::FeatureName(taskFeature), p_async.error);
                return;
            }
            const Geometry::GeometryResult& result = p_async.result;
            if (!result.ok) {
                CORE_WARN(
                    "[LinearPattern] {0}: the picked face is not planar, it cannot give "
                    "a direction",
                    FeatureOps::FeatureName(taskFeature));
                return;
            }
            applyPickedDirection(result.direction);
        });
    }

    void LinearPatternTask::applyPickedDirection(const Maths::FVector3& p_direction)
    {
        const FeatureRef feature = mInternal->feature;
        if (feature == nullptr) {
            return;
        }
        const gp_Dir direction(p_direction.x, p_direction.y, p_direction.z);
        if (mInternal->pickedDirection == 2) {
            FeatureOps::SetLinearDirection(feature, 2, direction);
            FeatureOps::SetLinearDirectionType2(
                feature, FeatureOps::LinearDirectionPickedEdge);
        }
        else {
            FeatureOps::SetLinearDirection(feature, 1, direction);
            FeatureOps::SetLinearDirectionType(
                feature, FeatureOps::LinearDirectionPickedEdge);
        }
        refreshPreview();
    }
}
