// No include guard: this file is included several times with a different DECL_GEOMETRY_API.
// The one place the geometry command set is declared; the macro expands it into:
//   - GeometryDriver's methods,
//   - GeometryDispatcher's function-pointer table,
//   - ConcreteDispatcher's unpacking thunks,
//   - GeometryCommandStream's recording methods.
//
//     DECL_GEOMETRY_API(methodName, paramsDecl, params)
//
//     methodName  the Driver method name, the same on every side
//     paramsDecl  the typed parameter list
//     params      the parameter names, in parentheses, for forwarding the call
//
// Every command is asynchronous from the producer's point of view: a result-producing command
// carries a GeometryResultHandle; a background command (BuildTessellation) has no result handle
// and reports through the registered tessellation callback.

#ifndef DECL_GEOMETRY_API
#error "DECL_GEOMETRY_API must be defined before including GeometryDriverAPI.inc"
#endif

DECL_GEOMETRY_API(CreateFeature,
	(std::string p_type, std::string p_name, std::string p_tag, int32_t p_addSubType,
		GeometryResultHandle p_result),
	(std::move(p_type), std::move(p_name), std::move(p_tag), p_addSubType, p_result))

DECL_GEOMETRY_API(DestroyFeature,
	(FeatureHandle p_feature, GeometryResultHandle p_result),
	(p_feature, p_result))

DECL_GEOMETRY_API(GetFeatureFloat,
	(FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result),
	(p_feature, p_property, p_result))

DECL_GEOMETRY_API(SetFeatureFloat,
	(FeatureHandle p_feature, uint32_t p_property, double p_value,
		GeometryResultHandle p_result),
	(p_feature, p_property, p_value, p_result))

DECL_GEOMETRY_API(GetFeatureDouble,
	(FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result),
	(p_feature, p_property, p_result))

DECL_GEOMETRY_API(SetFeatureDouble,
	(FeatureHandle p_feature, uint32_t p_property, double p_value,
		GeometryResultHandle p_result),
	(p_feature, p_property, p_value, p_result))

DECL_GEOMETRY_API(GetFeatureInt,
	(FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result),
	(p_feature, p_property, p_result))

DECL_GEOMETRY_API(SetFeatureInt,
	(FeatureHandle p_feature, uint32_t p_property, int32_t p_value,
		GeometryResultHandle p_result),
	(p_feature, p_property, p_value, p_result))

DECL_GEOMETRY_API(GetFeatureBool,
	(FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result),
	(p_feature, p_property, p_result))

DECL_GEOMETRY_API(SetFeatureBool,
	(FeatureHandle p_feature, uint32_t p_property, bool p_value,
		GeometryResultHandle p_result),
	(p_feature, p_property, p_value, p_result))

DECL_GEOMETRY_API(GetFeatureVector,
	(FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result),
	(p_feature, p_property, p_result))

DECL_GEOMETRY_API(SetFeatureVector,
	(FeatureHandle p_feature, uint32_t p_property, Maths::FVector3 p_value,
		GeometryResultHandle p_result),
	(p_feature, p_property, p_value, p_result))

DECL_GEOMETRY_API(GetFeatureVec,
	(FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result),
	(p_feature, p_property, p_result))

DECL_GEOMETRY_API(SetFeatureVec,
	(FeatureHandle p_feature, uint32_t p_property, Maths::FVector3 p_direction,
		GeometryResultHandle p_result),
	(p_feature, p_property, p_direction, p_result))

DECL_GEOMETRY_API(GetFeatureAxis,
	(FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result),
	(p_feature, p_property, p_result))

DECL_GEOMETRY_API(SetFeatureAxis,
	(FeatureHandle p_feature, uint32_t p_property, Maths::FVector3 p_origin,
		Maths::FVector3 p_direction, GeometryResultHandle p_result),
	(p_feature, p_property, p_origin, p_direction, p_result))

DECL_GEOMETRY_API(GetFeaturePlane,
	(FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result),
	(p_feature, p_property, p_result))

DECL_GEOMETRY_API(SetFeaturePlane,
	(FeatureHandle p_feature, uint32_t p_property, Maths::FVector3 p_origin,
		Maths::FVector3 p_normal, GeometryResultHandle p_result),
	(p_feature, p_property, p_origin, p_normal, p_result))

DECL_GEOMETRY_API(GetFeatureLink,
	(FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result),
	(p_feature, p_property, p_result))

DECL_GEOMETRY_API(SetFeatureLink,
	(FeatureHandle p_feature, uint32_t p_property, FeatureHandle p_linked,
		GeometryResultHandle p_result),
	(p_feature, p_property, p_linked, p_result))

DECL_GEOMETRY_API(GetFeatureLinks,
	(FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result),
	(p_feature, p_property, p_result))

DECL_GEOMETRY_API(SetFeatureLinks,
	(FeatureHandle p_feature, uint32_t p_property,
		std::vector<FeatureHandle> p_linked, GeometryResultHandle p_result),
	(p_feature, p_property, std::move(p_linked), p_result))

DECL_GEOMETRY_API(GetFeatureSubValues,
	(FeatureHandle p_feature, GeometryResultHandle p_result),
	(p_feature, p_result))

DECL_GEOMETRY_API(SetFeatureSubValues,
	(FeatureHandle p_feature, std::vector<std::string> p_values,
		GeometryResultHandle p_result),
	(p_feature, std::move(p_values), p_result))

DECL_GEOMETRY_API(GetFeatureReferenceNames,
	(FeatureHandle p_feature, GeometryResultHandle p_result),
	(p_feature, p_result))

DECL_GEOMETRY_API(SetFeatureReferenceNames,
	(FeatureHandle p_feature, std::vector<std::vector<std::string>> p_names,
		GeometryResultHandle p_result),
	(p_feature, std::move(p_names), p_result))

DECL_GEOMETRY_API(GetFeatureText,
	(FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result),
	(p_feature, p_property, p_result))

DECL_GEOMETRY_API(SetFeatureText,
	(FeatureHandle p_feature, uint32_t p_property, std::string p_value,
		GeometryResultHandle p_result),
	(p_feature, p_property, std::move(p_value), p_result))

DECL_GEOMETRY_API(GetFeatureStrings,
	(FeatureHandle p_feature, uint32_t p_property, GeometryResultHandle p_result),
	(p_feature, p_property, p_result))

DECL_GEOMETRY_API(SetFeatureStrings,
	(FeatureHandle p_feature, uint32_t p_property, std::vector<std::string> p_value,
		GeometryResultHandle p_result),
	(p_feature, p_property, std::move(p_value), p_result))

DECL_GEOMETRY_API(GetFeatureShape,
	(FeatureHandle p_feature, GeometryResultHandle p_result),
	(p_feature, p_result))

DECL_GEOMETRY_API(GetFeatureToolShape,
	(FeatureHandle p_feature, GeometryResultHandle p_result),
	(p_feature, p_result))

DECL_GEOMETRY_API(GetFeaturePreviewShape,
	(FeatureHandle p_feature, GeometryResultHandle p_result),
	(p_feature, p_result))

DECL_GEOMETRY_API(QueryFeatureDependencies,
	(FeatureHandle p_feature, GeometryResultHandle p_result),
	(p_feature, p_result))

DECL_GEOMETRY_API(QueryDependentFeatures,
	(FeatureHandle p_origin, std::vector<FeatureHandle> p_candidates,
		GeometryResultHandle p_result),
	(p_origin, std::move(p_candidates), p_result))

DECL_GEOMETRY_API(ResolveFeatureSubShape,
	(FeatureHandle p_feature, std::string p_reference, GeometryResultHandle p_result),
	(p_feature, std::move(p_reference), p_result))

DECL_GEOMETRY_API(QueryFeatureReference,
	(FeatureHandle p_feature, std::string p_reference, int32_t p_kind,
		GeometryResultHandle p_result),
	(p_feature, std::move(p_reference), p_kind, p_result))

DECL_GEOMETRY_API(SetFeatureShape,
	(FeatureHandle p_feature, Part::TopoShape p_shape, GeometryResultHandle p_result),
	(p_feature, std::move(p_shape), p_result))

DECL_GEOMETRY_API(SetSketchResult,
	(FeatureHandle p_feature, Part::TopoShape p_shape, Part::TopoShape p_profileShape,
		GeometryResultHandle p_result),
	(p_feature, std::move(p_shape), std::move(p_profileShape), p_result))

DECL_GEOMETRY_API(RecomputeFeature,
	(FeatureHandle p_feature, uint64_t p_generation, int32_t p_execute,
		std::vector<FeatureHandle> p_candidates),
	(p_feature, p_generation, p_execute, std::move(p_candidates)))

DECL_GEOMETRY_API(ExecuteFeaturePreview,
	(FeatureHandle p_feature, GeometryResultHandle p_result),
	(p_feature, p_result))

DECL_GEOMETRY_API(SetFeatureTransform,
	(FeatureHandle p_feature, Base::Matrix4D p_localMatrix,
		Maths::FVector3 p_localPosition, Maths::FVector3 p_worldPosition,
		Maths::FVector3 p_worldForward, Maths::FVector3 p_worldRight,
		Maths::FVector3 p_worldUp),
	(p_feature, p_localMatrix, p_localPosition, p_worldPosition, p_worldForward,
		p_worldRight, p_worldUp))

DECL_GEOMETRY_API(SetExtrudeUpToFaceTarget,
	(FeatureHandle p_feature, FeatureHandle p_target, std::string p_reference,
		std::vector<std::string> p_names, GeometryResultHandle p_result),
	(p_feature, p_target, std::move(p_reference), std::move(p_names), p_result))

DECL_GEOMETRY_API(ApplyExtrudeUpToFace,
	(FeatureHandle p_feature, Part::TopoShape p_picked, FeatureHandle p_target,
		std::string p_reference, GeometryResultHandle p_result),
	(p_feature, std::move(p_picked), p_target, std::move(p_reference), p_result))

DECL_GEOMETRY_API(MirrorApplyPlaneFromFace,
	(FeatureHandle p_feature, Part::TopoShape p_face, GeometryResultHandle p_result),
	(p_feature, std::move(p_face), p_result))

DECL_GEOMETRY_API(MirrorApplyPlaneFromReference,
	(FeatureHandle p_feature, FeatureHandle p_base, std::string p_reference,
		GeometryResultHandle p_result),
	(p_feature, p_base, std::move(p_reference), p_result))

DECL_GEOMETRY_API(ExecuteFeature,
	(FeatureHandle p_feature, GeometryResultHandle p_result),
	(p_feature, p_result))

DECL_GEOMETRY_API(RefineFeature,
	(FeatureHandle p_feature, GeometryResultHandle p_result),
	(p_feature, p_result))

DECL_GEOMETRY_API(CommitFeature,
	(FeatureHandle p_feature, uint64_t p_entityTag, uint64_t p_generation,
		GeometryResultHandle p_result),
	(p_feature, p_entityTag, p_generation, p_result))

DECL_GEOMETRY_API(ExecuteRefineCommitFeature,
	(FeatureHandle p_feature, uint64_t p_entityTag, uint64_t p_generation,
		GeometryResultHandle p_result),
	(p_feature, p_entityTag, p_generation, p_result))

DECL_GEOMETRY_API(MakeDoneFeature,
	(FeatureHandle p_feature, uint64_t p_entityTag, uint64_t p_generation,
		GeometryResultHandle p_result),
	(p_feature, p_entityTag, p_generation, p_result))

DECL_GEOMETRY_API(RebuildDependents,
	(std::vector<FeatureCommitTarget> p_targets, GeometryResultHandle p_condition,
		GeometryResultHandle p_result),
	(std::move(p_targets), p_condition, p_result))

DECL_GEOMETRY_API(QueryWorldTopoShape,
	(FeatureHandle p_feature, GeometryResultHandle p_result),
	(p_feature, p_result))

DECL_GEOMETRY_API(QueryBaseSolidShape,
	(FeatureHandle p_feature, GeometryResultHandle p_result),
	(p_feature, p_result))

DECL_GEOMETRY_API(QueryBaseSubShapes,
	(FeatureHandle p_feature, GeometryResultHandle p_result),
	(p_feature, p_result))

DECL_GEOMETRY_API(QueryProfileFace,
	(FeatureHandle p_feature, GeometryResultHandle p_result),
	(p_feature, p_result))

DECL_GEOMETRY_API(QuerySubShape,
	(TopoDS_Shape p_shape, int32_t p_type, int32_t p_index, GeometryResultHandle p_result),
	(p_shape, p_type, p_index, p_result))

DECL_GEOMETRY_API(MeasureShape,
	(TopoDS_Shape p_shape, int32_t p_kind, GeometryResultHandle p_result),
	(p_shape, p_kind, p_result))

DECL_GEOMETRY_API(QueryFacePlane,
	(TopoDS_Shape p_shape, GeometryResultHandle p_result),
	(p_shape, p_result))

DECL_GEOMETRY_API(QueryFaceNormal,
	(TopoDS_Shape p_shape, GeometryResultHandle p_result),
	(p_shape, p_result))

DECL_GEOMETRY_API(QueryCurveAxis,
	(TopoDS_Shape p_shape, GeometryResultHandle p_result),
	(p_shape, p_result))

DECL_GEOMETRY_API(QueryDistance,
	(TopoDS_Shape p_shapeA, TopoDS_Shape p_shapeB, GeometryResultHandle p_result),
	(p_shapeA, p_shapeB, p_result))

DECL_GEOMETRY_API(ComputeUpToFace,
	(TopoDS_Shape p_upToFace, TopoDS_Shape p_support, TopoDS_Shape p_sketch,
		std::string p_method, Maths::FVector3 p_dir, GeometryResultHandle p_result),
	(p_upToFace, p_support, p_sketch, std::move(p_method), p_dir, p_result))

DECL_GEOMETRY_API(QueryContinuousEdges,
	(TopoDS_Shape p_shape, TopoDS_Shape p_face, GeometryResultHandle p_result),
	(p_shape, p_face, p_result))

DECL_GEOMETRY_API(QueryAdjacentFacesFromEdge,
	(TopoDS_Shape p_edge, TopoDS_Shape p_base, GeometryResultHandle p_result),
	(p_edge, p_base, p_result))

DECL_GEOMETRY_API(QueryDraggerPlacement,
	(TopoDS_Shape p_edge, TopoDS_Shape p_face, GeometryResultHandle p_result),
	(p_edge, p_face, p_result))

DECL_GEOMETRY_API(QueryProfileCenter,
	(TopoDS_Shape p_profile, GeometryResultHandle p_result),
	(p_profile, p_result))

DECL_GEOMETRY_API(QueryEdgeDressupPlacement,
	(FeatureHandle p_feature, GeometryResultHandle p_result),
	(p_feature, p_result))

DECL_GEOMETRY_API(MakeBox,
	(double p_width, double p_depth, double p_height, GeometryResultHandle p_result),
	(p_width, p_depth, p_height, p_result))

DECL_GEOMETRY_API(MakeCylinder,
	(double p_radius, double p_height, GeometryResultHandle p_result),
	(p_radius, p_height, p_result))

DECL_GEOMETRY_API(MakeSphere,
	(double p_radius, GeometryResultHandle p_result),
	(p_radius, p_result))

DECL_GEOMETRY_API(MakeCone,
	(double p_radiusBottom, double p_radiusTop, double p_height,
		GeometryResultHandle p_result),
	(p_radiusBottom, p_radiusTop, p_height, p_result))

DECL_GEOMETRY_API(TransformShape,
	(GeometryResultHandle p_shape, Base::Matrix4D p_matrix, GeometryResultHandle p_result),
	(p_shape, p_matrix, p_result))

DECL_GEOMETRY_API(ExportShape,
	(TopoDS_Shape p_shape, std::string p_path, int32_t p_format),
	(p_shape, std::move(p_path), p_format))

DECL_GEOMETRY_API(BuildTessellation,
	(TopoDS_Shape p_shape, uint64_t p_entityTag, uint64_t p_generation),
	(p_shape, p_entityTag, p_generation))

DECL_GEOMETRY_API(BuildTessellationFromResult,
	(GeometryResultHandle p_shape, uint64_t p_entityTag, uint64_t p_generation),
	(p_shape, p_entityTag, p_generation))

DECL_GEOMETRY_API(BuildFeatureTessellation,
	(FeatureHandle p_feature, uint64_t p_entityTag, uint64_t p_generation),
	(p_feature, p_entityTag, p_generation))

#undef DECL_GEOMETRY_API
