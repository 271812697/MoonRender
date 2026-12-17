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

DECL_GEOMETRY_API(ExecuteFeature,
	(FeatureHandle p_feature, GeometryResultHandle p_result),
	(p_feature, p_result))

DECL_GEOMETRY_API(RefineFeature,
	(FeatureHandle p_feature, GeometryResultHandle p_result),
	(p_feature, p_result))

DECL_GEOMETRY_API(BuildSketch,
	(SketchHandle p_sketch, GeometryResultHandle p_result),
	(p_sketch, p_result))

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
	(TopoDS_Shape p_shape, Base::Matrix4D p_matrix, GeometryResultHandle p_result),
	(p_shape, p_matrix, p_result))

DECL_GEOMETRY_API(ExportShape,
	(TopoDS_Shape p_shape, std::string p_path, int32_t p_format,
		GeometryResultHandle p_result),
	(p_shape, std::move(p_path), p_format, p_result))

DECL_GEOMETRY_API(BuildTessellation,
	(TopoDS_Shape p_shape, uint64_t p_entityTag, uint64_t p_generation),
	(p_shape, p_entityTag, p_generation))

#undef DECL_GEOMETRY_API
