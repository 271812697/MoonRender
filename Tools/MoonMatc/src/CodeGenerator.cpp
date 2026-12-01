// The stage code generator: see CodeGenerator.h. Everything that turns the material model into
// GLSL text lives here; ShaderGenerator only decides the order and splices the include files in.

#include "CodeGenerator.h"

#include <algorithm>
#include <regex>
#include <sstream>
#include <string>

#include <Rendering/Data/EngineDescriptorSets.h>

#include "SibGenerator.h"
#include "UibGenerator.h"

namespace Moon::Matc
{
	namespace
	{
		/** When a MaterialInputs field exists, and when initMaterial() gives it a default. Two
		 * separate guards because filament's own header does that: `clearCoat` and `anisotropy`
		 * are always declared but only initialized when the material uses them. */
		enum class InputGuard
		{
			Always,
			Lit,                 // !defined(SHADING_MODEL_UNLIT)
			Has,                 // defined(MATERIAL_HAS_<this field>)
			HasNormal,           // defined(MATERIAL_HAS_NORMAL)
			HasBentNormal,       // defined(MATERIAL_HAS_BENT_NORMAL)
			HasClearCoatNormal,  // defined(MATERIAL_HAS_CLEAR_COAT) && defined(MATERIAL_HAS_CLEAR_COAT_NORMAL)
			HasPostLightingColor,// defined(MATERIAL_HAS_POST_LIGHTING_COLOR)
		};

		struct InputField
		{
			const char* name;
			const char* define;      // the suffix: MATERIAL_HAS_<define>
			const char* type;
			const char* initializer;
			InputGuard declaration;
			InputGuard initialization;
		};

		/** filament's shaders/src/surface_material_inputs.fs, field for field and guard for guard,
		 * minus the shading models this engine does not have (cloth / subsurface / specular
		 * glossiness). Keeping the order and the defaults identical is what makes the generated
		 * struct comparable with the reference file - the surface prelude reads these fields. */
		constexpr InputField kInputFields[] = {
			{ "baseColor",            "BASE_COLOR",            "vec4",  "vec4(1.0)",                  InputGuard::Always, InputGuard::Always },
			{ "roughness",            "ROUGHNESS",             "float", "1.0",                        InputGuard::Lit,    InputGuard::Lit },
			{ "metallic",             "METALLIC",              "float", "0.0",                        InputGuard::Lit,    InputGuard::Lit },
			{ "reflectance",          "REFLECTANCE",           "float", "0.5",                        InputGuard::Lit,    InputGuard::Lit },
			{ "ambientOcclusion",     "AMBIENT_OCCLUSION",     "float", "1.0",                        InputGuard::Lit,    InputGuard::Lit },
			{ "emissive",             "EMISSIVE",              "vec4",  "vec4(vec3(0.0), 1.0)",       InputGuard::Always, InputGuard::Always },
			{ "sheenColor",           "SHEEN_COLOR",           "vec3",  "vec3(0.0)",                  InputGuard::Has,    InputGuard::Has },
			{ "sheenRoughness",       "SHEEN_ROUGHNESS",       "float", "0.0",                        InputGuard::Has,    InputGuard::Has },
			{ "clearCoat",            "CLEAR_COAT",            "float", "1.0",                        InputGuard::Always, InputGuard::Has },
			{ "clearCoatRoughness",   "CLEAR_COAT_ROUGHNESS",  "float", "0.0",                        InputGuard::Always, InputGuard::Has },
			{ "anisotropy",           "ANISOTROPY",            "float", "0.0",                        InputGuard::Always, InputGuard::Has },
			{ "anisotropyDirection",  "ANISOTROPY_DIRECTION",  "vec3",  "vec3(1.0, 0.0, 0.0)",        InputGuard::Always, InputGuard::Has },
			{ "thickness",            "THICKNESS",             "float", "0.5",                        InputGuard::Lit,    InputGuard::Lit },
			{ "subsurfacePower",      "SUBSURFACE_POWER",      "float", "12.234",                     InputGuard::Has,    InputGuard::Has },
			{ "subsurfaceColor",      "SUBSURFACE_COLOR",      "vec3",  "vec3(1.0)",                  InputGuard::Has,    InputGuard::Has },
			{ "absorption",           "ABSORPTION",            "vec3",  "vec3(0.0)",                  InputGuard::Lit,    InputGuard::Has },
			{ "transmission",         "TRANSMISSION",          "float", "1.0",                        InputGuard::Lit,    InputGuard::Has },
			{ "ior",                  "IOR",                   "float", "1.5",                        InputGuard::Lit,    InputGuard::Has },
			{ "specularFactor",       "SPECULAR_FACTOR",       "float", "1.0",                        InputGuard::Has,    InputGuard::Has },
			{ "specularColorFactor",  "SPECULAR_COLOR_FACTOR", "vec3",  "vec3(1.0)",                  InputGuard::Has,    InputGuard::Has },
			{ "shadowStrength",       "SHADOW_STRENGTH",       "float", "0.0",                        InputGuard::Has,    InputGuard::Has },
			{ "normal",               "NORMAL",                "vec3",  "vec3(0.0, 0.0, 1.0)",        InputGuard::HasNormal, InputGuard::HasNormal },
			{ "bentNormal",           "BENT_NORMAL",           "vec3",  "vec3(0.0, 0.0, 1.0)",        InputGuard::HasBentNormal, InputGuard::HasBentNormal },
			{ "clearCoatNormal",      "CLEAR_COAT_NORMAL",     "vec3",  "vec3(0.0, 0.0, 1.0)",        InputGuard::HasClearCoatNormal, InputGuard::HasClearCoatNormal },
			{ "postLightingColor",    "POST_LIGHTING_COLOR",   "vec4",  "vec4(0.0)",                  InputGuard::HasPostLightingColor, InputGuard::HasPostLightingColor },
			{ "postLightingMixFactor","POST_LIGHTING_MIX_FACTOR","float","1.0",                        InputGuard::HasPostLightingColor, InputGuard::HasPostLightingColor },
		};

		/** The GLSL spelling of a block field type (filament's getUniformTypeName). */
		const char* BlockTypeGlsl(Rendering::Data::BufferInterfaceBlock::Type p_type)
		{
			using Type = Rendering::Data::BufferInterfaceBlock::Type;
			switch (p_type)
			{
			case Type::BOOL: return "bool";
			case Type::BOOL2: return "bvec2";
			case Type::BOOL3: return "bvec3";
			case Type::BOOL4: return "bvec4";
			case Type::INT: return "int";
			case Type::INT2: return "ivec2";
			case Type::INT3: return "ivec3";
			case Type::INT4: return "ivec4";
			case Type::UINT: return "uint";
			case Type::UINT2: return "uvec2";
			case Type::UINT3: return "uvec3";
			case Type::UINT4: return "uvec4";
			case Type::FLOAT: return "float";
			case Type::FLOAT2: return "vec2";
			case Type::FLOAT3: return "vec3";
			case Type::FLOAT4: return "vec4";
			case Type::MAT2: return "mat2";
			case Type::MAT3: return "mat3";
			case Type::MAT4: return "mat4";
			default: return "float";
			}
		}
	}

	CodeGenerator::CodeGenerator(const MaterialBuilder& p_material, std::set<std::string> p_writtenFields)
		: m_material(p_material)
		, m_writtenFields(std::move(p_writtenFields))
	{
	}

	/** The fields a material's own code writes. filament runs a real AST pass for this
	 * (libs/filamat/src/sca/ASTHelpers.cpp, PropertyFinder); anchoring the scan on the
	 * variables that are declared as `MaterialInputs` gets the same answer for code that
	 * names them, and cannot mistake another struct's fields (`FilamentMaterialInputs
	 * material;` in the Filament port) for these. The scan only sees the material's own
	 * block, not what an #include writes - those are the engine's, and they write their own
	 * struct in the current code. */
	std::set<std::string> CodeGenerator::WrittenInputFields(const std::string& p_body)
	{
		std::set<std::string> written;

		static const std::regex kDeclaration(R"(\bMaterialInputs\s+([A-Za-z_][A-Za-z0-9_]*))");
		std::vector<std::string> variables;
		for (auto it = std::sregex_iterator(p_body.begin(), p_body.end(), kDeclaration);
			it != std::sregex_iterator(); ++it)
		{
			const std::string name = (*it)[1].str();
			if (std::ranges::find(variables, name) == variables.end())
			{
				variables.push_back(name);
			}
		}

		for (const std::string& variable : variables)
		{
			// `m.roughness = ...`, `m.baseColor.rgb = ...`, `m.emissive += ...`: any component
			// and any compound assignment counts as "the material writes this field". A
			// comparison (`==`) is a read.
			const std::regex write("\\b" + variable
				+ R"(\s*\.\s*([A-Za-z_][A-Za-z0-9_]*)(\s*\.\s*[A-Za-z_][A-Za-z0-9_]*)*\s*(\+|-|\*|/)?=(?!=))");
			for (auto it = std::sregex_iterator(p_body.begin(), p_body.end(), write);
				it != std::sregex_iterator(); ++it)
			{
				written.insert((*it)[1].str());
			}
		}
		return written;
	}

	/** filament's synthetic MATERIAL_NEEDS_TBN: the four fields that read the tangent frame. */
	bool CodeGenerator::NeedsTangentFrame(const std::set<std::string>& p_writtenFields)
	{
		return p_writtenFields.contains("normal")
			|| p_writtenFields.contains("bentNormal")
			|| p_writtenFields.contains("clearCoatNormal")
			|| p_writtenFields.contains("anisotropy");
	}

	/** The MaterialInputs the material() entry point writes, the function that fills them
	 * with defaults, and the function that turns them into a colour.
	 *
	 * Names and shape follow filament: `MaterialInputs inputs; initMaterial(inputs);
	 * material(inputs); fragColor = evaluateMaterial(inputs);` is exactly what its generated
	 * surface_main.fs does (shaders/src/surface_main.fs:50-56); the fields, their order, their
	 * defaults and their guards are surface_material_inputs.fs. The `MATERIAL_HAS_*` defines at
	 * the top are the material-level half of filament's material system: they say which of
	 * these fields this material actually writes, so the surface prelude can compile the
	 * unused lobes out. */
	std::string CodeGenerator::GenerateMaterialInputs() const
	{
		const bool lit = (m_material.shadingModel != "unlit");
		std::ostringstream out;

		const auto inputGuardOpen = [](InputGuard p_guard, const InputField& p_field) -> std::string
		{
			switch (p_guard)
			{
			case InputGuard::Always: return {};
			case InputGuard::Lit: return "#if !defined(SHADING_MODEL_UNLIT)\n";
			case InputGuard::Has: return std::string("#if defined(MATERIAL_HAS_") + p_field.define + ")\n";
			case InputGuard::HasNormal: return "#if defined(MATERIAL_HAS_NORMAL)\n";
			case InputGuard::HasBentNormal: return "#if defined(MATERIAL_HAS_BENT_NORMAL)\n";
			case InputGuard::HasClearCoatNormal:
				return "#if defined(MATERIAL_HAS_CLEAR_COAT) && defined(MATERIAL_HAS_CLEAR_COAT_NORMAL)\n";
			case InputGuard::HasPostLightingColor: return "#if defined(MATERIAL_HAS_POST_LIGHTING_COLOR)\n";
			}
			return {};
		};

		// --- the material's own defines -------------------------------------------------
		out << "// material defines (filament's MATERIAL_HAS_*): derived from what the code below\n"
			<< "// writes, so the surface prelude compiles the unused lobes out.\n"
			<< (lit ? "#define SHADING_MODEL_LIT\n" : "#define SHADING_MODEL_UNLIT\n");
		for (const InputField& field : kInputFields)
		{
			if (m_writtenFields.contains(field.name))
			{
				out << "#define MATERIAL_HAS_" << field.define << "\n";
			}
		}

		// filament's synthetic define: the four fields that need a tangent frame.
		const bool needsTbn = NeedsTangentFrame(m_writtenFields);
		out << "#define MATERIAL_NEEDS_TBN " << (needsTbn ? 1 : 0) << "\n"
			<< "#define GEOMETRIC_SPECULAR_AA " << (m_material.specularAntiAliasing && lit ? 1 : 0) << "\n"
			<< "#define CLEAR_COAT_IOR_CHANGE " << (m_material.clearCoatIorChange ? 1 : 0) << "\n\n";

		// --- the struct ------------------------------------------------------------------
		out << "struct MaterialInputs {\n";
		for (const InputField& field : kInputFields)
		{
			const std::string guard = inputGuardOpen(field.declaration, field);
			if (!guard.empty())
			{
				out << "  " << guard;
			}
			out << "    " << field.type << " " << field.name << ";\n";
			if (!guard.empty())
			{
				out << "#endif\n";
			}
		}
		out << "};\n\n";

		// --- the defaults ----------------------------------------------------------------
		out << "void initMaterial(out MaterialInputs m) {\n";
		for (const InputField& field : kInputFields)
		{
			const std::string guard = inputGuardOpen(field.initialization, field);
			if (!guard.empty())
			{
				out << "  " << guard;
			}
			out << "    m." << field.name << " = " << field.initializer << ";\n";
			if (!guard.empty())
			{
				out << "#endif\n";
			}
		}
		out << "}\n\n"
			// The .shader files call it prepareMaterial(); keeping the alias means a shader
			// written either way compiles.
			<< "void prepareMaterial(out MaterialInputs m) { initMaterial(m); }\n\n";

		// --- the shading model's verdict --------------------------------------------------
		// Unlit is the whole of what this engine can evaluate so far; a lit material's
		// evaluateMaterial() comes from the surface prelude that matc splices in for the
		// `lit` shading model, so it is only forward-declared here.
		out << (lit
			? "vec4 evaluateMaterial(inout MaterialInputs m);\n"
			// filament's surface_shading_unlit.fs: the base colour plus the emissive's rgb;
			// the emissive does not touch alpha.
			: "vec4 evaluateMaterial(inout MaterialInputs m) {\n"
			  "    vec4 color = m.baseColor;\n"
			  "#if defined(MATERIAL_HAS_EMISSIVE)\n"
			  "    color.rgb += m.emissive.rgb;\n"
			  "#endif\n"
			  "    return color;\n"
			  "}\n");
		return out.str();
	}

	/** The varyings both stages agree on. Part of the prelude - the material's entry point
	 * may read them, so they have to be declared before it, which is what filament does in
	 * surface_varyings.glsl (and what post_process_main.vs/.fs pass instead of them).
	 *
	 * `p_needsTbn` adds the world tangent frame, filament's `shading_tangentToWorld`: a material
	 * that writes `material.normal` / `material.anisotropyDirection` reads it, and a material
	 * that writes neither never pays for it. */
	std::string CodeGenerator::GenerateVaryings(bool p_vertex, bool p_needsTbn) const
	{
		std::ostringstream out;
		if (m_material.domain == "postProcess")
		{
			// A full-screen pass only carries texture coordinates between the stages.
			out << (p_vertex ? "out vec2 TexCoords;\n\n" : "in vec2 TexCoords;\n\n");
			return out.str();
		}
		out << (p_vertex ? "out VS_OUT {\n" : "in VS_OUT {\n")
			<< "    vec3 FragPos;\n"
			<< "    vec2 TexCoords;\n"
			<< "    vec3 Normal;\n";
		if (p_needsTbn)
		{
			out << "#if MATERIAL_NEEDS_TBN\n"
				<< "    mat3 TBN; // world tangent frame: T, B, N (filament's shading_tangentToWorld)\n"
				<< "#endif\n";
		}
		out << (p_vertex ? "} vs_out;\n\n" : "} fs_in;\n\n");
		return out.str();
	}

	/** Vertex attributes the material declares (material { vertexAttributes : [...] }) become
	 * layout qualifiers and HAS_ATTRIBUTE_* defines, the way filament's material builder turns
	 * its required attributes into shader defines. The declaration order is the attribute
	 * order of the mesh, so the same material cannot serve two different vertex layouts; that
	 * is exactly filament's model (a material owns its vertex layout). */
	std::string CodeGenerator::GenerateAttributes(Stage p_stage) const
	{
		struct Entry
		{
			const char* name;
			const char* glslType;
			const char* variable;
		};
		static constexpr Entry kEntries[] = {
			{ "POSITION", "vec3", "geo_Pos" },
			{ "UV0", "vec2", "geo_TexCoords" },
			{ "NORMAL", "vec3", "geo_Normal" },
			{ "TANGENT", "vec3", "geo_Tangent" },
			{ "BITANGENT", "vec3", "geo_Bitangent" },
			{ "DOMAIN_ID", "vec2", "geo_DomainId" },
		};

		std::ostringstream out;
		uint32_t location = 0;
		for (const std::string& name : m_material.vertexAttributes)
		{
			for (const Entry& entry : kEntries)
			{
				if (name == entry.name)
				{
					if (p_stage == Stage::Vertex)
					{
						out << "layout(location = " << location << ") in " << entry.glslType
							<< " " << entry.variable << ";\n";
					}
					out << "#define HAS_ATTRIBUTE_" << entry.name << "\n";
					++location;
					break;
				}
			}
		}
		return out.str();
	}

	/** The vertex main: the transform the entry point is not allowed to touch. Copied from
	 * what Unlit/Standard.shader do by hand today, and from filament's post_process_main.vs for
	 * the full-screen case.
	 *
	 * Only generated for a stage that does not own its main() - see BuildStage. */
	std::string CodeGenerator::GenerateVertexSkeleton(bool p_hasUserVertex, bool p_needsTbn) const
	{
		std::ostringstream out;
		if (m_material.domain == "postProcess")
		{
			// The quad comes in in clip space; there is no model matrix and no normal.
			out << "layout (location = 0) in vec2 geo_Pos;\n"
				<< "layout (location = 1) in vec2 geo_TexCoords;\n\n"
				<< "void main() {\n"
					<< "    TexCoords = geo_TexCoords;\n"
					<< "    gl_Position = vec4(geo_Pos, 0.0, 1.0);\n"
					<< "}\n";
			return out.str();
		}
		out << "layout (location = 0) in vec3 geo_Pos;\n"
			<< "layout (location = 1) in vec2 geo_TexCoords;\n"
			<< "layout (location = 2) in vec3 geo_Normal;\n";
		if (p_needsTbn)
		{
			// Geometry::Vertex: position, texCoords, normal, tangent, bitangent.
			out << "#if MATERIAL_NEEDS_TBN\n"
				<< "layout (location = 3) in vec3 geo_Tangent;\n"
				<< "layout (location = 4) in vec3 geo_Bitangent;\n"
				<< "#endif\n";
		}
		// The stub is only for a material that has no vertex block of its own; a material
		// that has one would otherwise get two definitions of the same function.
		if (!p_hasUserVertex)
		{
			out << "void materialVertex(inout vec3 position, inout vec2 texCoords, inout vec3 normal) { }\n\n";
		}
		out << "void main() {\n"
			<< "    vec3 position = geo_Pos;\n"
			<< "    vec2 texCoords = geo_TexCoords;\n"
			<< "    vec3 normal = geo_Normal;\n"
			<< "    materialVertex(position, texCoords, normal);\n"
			<< "    vs_out.FragPos = vec3(ubo_Model * vec4(position, 1.0));\n"
			<< "    vs_out.TexCoords = texCoords;\n"
			// The normal matrix, not the model matrix: a non-uniform scale shears the normal off
			// the surface otherwise. Every hand-written vertex stage in the engine already does
			// this (filament keeps a per-object normal matrix in ObjectUniforms instead).
			<< "    vs_out.Normal = normalize(mat3(transpose(inverse(ubo_Model))) * normal);\n";
		if (p_needsTbn)
		{
			out << "#if MATERIAL_NEEDS_TBN\n"
				<< "    vs_out.TBN = ConstructTBN(ubo_Model, normal, geo_Tangent, geo_Bitangent);\n"
				<< "#endif\n";
		}
		out << "    gl_Position = ubo_Projection * ubo_View * vec4(vs_out.FragPos, 1.0);\n"
			<< "}\n";
		return out.str();
	}

	/** The fragment main, copied in shape from filament's surface_main.fs:50-56: fill the
	 * inputs with defaults, run the material's entry point, then let the shading model turn
	 * them into a colour. Only generated for a stage that does not own its main(). */
	std::string CodeGenerator::GenerateFragmentSkeleton() const
	{
		std::ostringstream out;
		out << "out vec4 FRAGMENT_COLOR;\n\n"
			<< "void main() {\n"
			<< "    MaterialInputs inputs;\n"
			<< "    initMaterial(inputs);\n\n"
			<< "    // Invoke user code\n"
			<< "    material(inputs);\n\n"
			<< "    FRAGMENT_COLOR = evaluateMaterial(inputs);\n"
			<< "}\n";
		return out.str();
	}

	/** The `lit` shading model's half of the generated fragment stage: the surface stack plus
	 * the two entry points into it.
	 *
	 * filament's ShaderGenerator splices the same files in for Shading::LIT
	 * (libs/filamat/src/shaders/ShaderGenerator.cpp:1151-1197): surface_lighting,
	 * surface_shadowing, surface_brdf, surface_shading_model_standard, ambient occlusion,
	 * surface_light_indirect, surface_light_directional/punctual and surface_shading_lit. Here
	 * they are the ported Lighting/Filament/* files, #included rather than embedded so there is
	 * exactly one copy of the reference code.
	 *
	 * Two entry points, because a material can be either kind of fragment stage:
	 *  - `evaluateSurface(m, fragPos, geometricNormal, shadingNormal, clearCoatNormal, v)` is
	 *    varying-agnostic and what a **raw** stage (one that writes its own `main()`, like the
	 *    CAD one with its geometry-stage edge equations) calls after it filled the inputs;
	 *  - `evaluateMaterial(m)` is the skeleton's version: it derives position, normals and the
	 *    view vector from the generated varyings and forwards to `evaluateSurface`.
	 *
	 * `MaterialInputs` -> `FilamentMaterialInputs` is the debt this slice leaves: the surface
	 * stack still takes its own struct, so the copy happens here. It goes away when the ported
	 * files take `MaterialInputs` directly. */
	std::string CodeGenerator::GenerateLitSurface(bool p_skeletonStage) const
	{
		std::ostringstream out;
		out << "\n#line 1 \"<lit surface>\"\n"
			<< "// The surface prelude is emitted after the material's parameters, so it can read\n"
			<< "// them plus the injected engine globals.\n"
			<< "#include \":Shaders/Lighting/Filament/surface_lighting.glsl\"\n\n"
			// filament's getWorldNormalVector(): the material writes a tangent-space normal and
			// the framework puts it in world space through the interpolated tangent frame. A
			// mesh without usable tangents (nothing generates them for the imported models yet)
			// would turn that into garbage, so a degenerate frame falls back to the geometric
			// normal instead of shading with NaNs.
			<< "vec3 tangentSpaceToWorld(mat3 tbn, vec3 tangentNormal, vec3 geometricNormal)\n"
			<< "{\n"
			<< "    const bool hasFrame = length(tbn[0]) > 1.0e-5 && length(tbn[1]) > 1.0e-5;\n"
			<< "    return hasFrame ? normalize(tbn * tangentNormal) : geometricNormal;\n"
			<< "}\n\n"
			<< "vec4 evaluateSurface(MaterialInputs m, vec3 fragPos, vec3 geometricNormal,\n"
			<< "    vec3 shadingNormal, vec3 clearCoatNormal, vec3 v)\n"
			<< "{\n"
			<< "    FilamentMaterialInputs inputs;\n"
			<< "    inputs.baseColor = m.baseColor.rgb;\n"
			<< "#if !defined(SHADING_MODEL_UNLIT)\n"
			<< "    inputs.roughness = m.roughness;\n"
			<< "    inputs.metallic = saturate(m.metallic);\n"
			<< "    inputs.reflectance = m.reflectance;\n"
			<< "    inputs.ambientOcclusion = saturate(m.ambientOcclusion);\n"
			<< "#endif\n"
			<< "#if defined(MATERIAL_HAS_CLEAR_COAT)\n"
			<< "    inputs.clearCoat = m.clearCoat;\n"
			<< "    inputs.clearCoatRoughness = m.clearCoatRoughness;\n"
			<< "#else\n"
			<< "    inputs.clearCoat = 0.0;\n"
			<< "    inputs.clearCoatRoughness = 0.0;\n"
			<< "#endif\n"
			<< "#if defined(MATERIAL_HAS_THICKNESS)\n"
			<< "    inputs.thickness = m.thickness;\n"
			<< "#else\n"
			<< "    inputs.thickness = 0.0;\n"
			<< "#endif\n"
			<< "#if defined(MATERIAL_HAS_TRANSMISSION)\n"
			<< "    inputs.transmission = m.transmission;\n"
			<< "#else\n"
			<< "    inputs.transmission = 0.0;\n"
			<< "#endif\n"
			<< "#if defined(MATERIAL_HAS_ABSORPTION)\n"
			<< "    inputs.absorption = m.absorption;\n"
			<< "#else\n"
			<< "    inputs.absorption = vec3(0.0);\n"
			<< "#endif\n"
			<< "#if defined(MATERIAL_HAS_IOR)\n"
			<< "    inputs.refractionIndex = m.ior;\n"
			<< "#else\n"
			<< "    inputs.refractionIndex = 1.5;\n"
			<< "#endif\n"
			<< "#if defined(MATERIAL_HAS_SPECULAR_FACTOR)\n"
			<< "    inputs.specularFactor = m.specularFactor;\n"
			<< "#else\n"
			<< "    inputs.specularFactor = 1.0;\n"
			<< "#endif\n"
			<< "#if defined(MATERIAL_HAS_SPECULAR_COLOR_FACTOR)\n"
			<< "    inputs.specularColorFactor = m.specularColorFactor;\n"
			<< "#else\n"
			<< "    inputs.specularColorFactor = vec3(1.0);\n"
			<< "#endif\n"
			<< "#if defined(MATERIAL_HAS_EMISSIVE)\n"
			<< "    inputs.emissive = m.emissive.rgb;\n"
			<< "#else\n"
			<< "    inputs.emissive = vec3(0.0);\n"
			<< "#endif\n\n"
			<< "    FilamentMaterialInputs filtered = inputs;\n"
			<< "#if GEOMETRIC_SPECULAR_AA\n"
			<< "    filtered.roughness = normalFiltering(inputs.roughness, geometricNormal);\n"
			<< "    filtered.clearCoatRoughness = normalFiltering(inputs.clearCoatRoughness, geometricNormal);\n"
			<< "#endif\n\n"
			<< "    const PixelParams pixel = preparePixelParams(filtered, shadingNormal, v, _BRDFLut, clearCoatNormal);\n"
			<< "    vec3 color = evaluateFilamentSurface(inputs, pixel, fragPos, shadingNormal, v,\n"
			<< "        _IrradianceCube, _PrefilterCube, _BRDFLut);\n"
			<< "    color += inputs.emissive;\n"
			<< "    return vec4(color, m.baseColor.a);\n"
			<< "}\n";

		if (p_skeletonStage)
		{
			out << "\n"
				<< "vec4 evaluateMaterial(inout MaterialInputs m)\n"
				<< "{\n"
				<< "    const vec3 v = normalize(ubo_ViewPos - fs_in.FragPos);\n"
				<< "    const vec3 geometricNormal = normalize(fs_in.Normal);\n"
				<< "#if defined(MATERIAL_HAS_NORMAL)\n"
				<< "#if MATERIAL_NEEDS_TBN\n"
				<< "    const vec3 n = tangentSpaceToWorld(fs_in.TBN, m.normal, geometricNormal);\n"
				<< "#else\n"
				<< "    const vec3 n = geometricNormal;\n"
				<< "#endif\n"
				<< "#else\n"
				<< "    const vec3 n = geometricNormal;\n"
				<< "#endif\n"
				<< "#if defined(MATERIAL_HAS_CLEAR_COAT_NORMAL)\n"
				<< "#if MATERIAL_NEEDS_TBN\n"
				<< "    const vec3 clearCoatNormal = tangentSpaceToWorld(fs_in.TBN, m.clearCoatNormal, geometricNormal);\n"
				<< "#else\n"
				<< "    const vec3 clearCoatNormal = geometricNormal;\n"
				<< "#endif\n"
				<< "#else\n"
				<< "    const vec3 clearCoatNormal = geometricNormal;\n"
				<< "#endif\n"
				<< "    return evaluateSurface(m, fs_in.FragPos, geometricNormal, n, clearCoatNormal, v);\n"
				<< "}\n";
		}
		return out.str();
	}

	/** The `#define`s one variant is compiled with: the stage, then the pass, then the
	 * features. The stage one is what lets Common/Utils.glsl keep its derivative helper out
	 * of the stages that cannot call it (see ComputeTBN there). */
	std::string CodeGenerator::GenerateVariantDefines(const PassVariant& p_variant, Stage p_stage, const std::string& p_stageText)
	{
		std::ostringstream out;
		out << (p_stage == Stage::Vertex ? "#define MOON_STAGE_VERTEX\n"
			: p_stage == Stage::Fragment ? "#define MOON_STAGE_FRAGMENT\n"
			: "#define MOON_STAGE_GEOMETRY\n");
		if (!p_variant.pass.empty())
		{
			out << "#define " << p_variant.pass << "\n";
		}
		for (const std::string& feature : p_variant.features)
		{
			// A define the stage never mentions cannot change its code. Dropping it lets
			// variants that differ only in unused bits share one compiled stage text, which
			// is what keeps 128 keyed variants down to the handful with different code.
			if (!p_stageText.empty() && p_stageText.find(feature) == std::string::npos)
			{
				continue;
			}
			out << "#define " << feature << "\n";
		}
		return out.str();
	}

	/** The (field, define) pairs the material-defines dump lists, in the order the surface
	 * model declares them; Matc.cpp asks for them instead of reaching into kInputFields. */
	std::vector<std::string> CodeGenerator::WrittenInputDefines(const std::set<std::string>& p_writtenFields)
	{
		std::vector<std::string> defines;
		for (const InputField& field : kInputFields)
		{
			if (p_writtenFields.contains(field.name))
			{
				defines.emplace_back(field.define);
			}
		}
		return defines;
	}

	/** The engine's blocks and the per-view samplers, in descriptor-set order: what every stage
	 * declares before its first line of material code. The blocks come from UibGenerator, so a
	 * field added there is a field every stage has.
	 *
	 * This replaces the `#include "Common/Buffers/EngineUBO.glsl"`-and-friends prelude the tool
	 * used to splice: the GLSL is generated from the description now, and the .glsl files are gone. */
	std::string CodeGenerator::GenerateEnginePrelude() const
	{
		std::ostringstream out;

		const auto emitSet = [this, &out](const auto& p_bindings)
		{
			for (const auto& binding : p_bindings)
			{
				if (const Rendering::Data::BufferInterfaceBlock* block =
						UibGenerator::Find(binding.name))
				{
					out << GenerateBufferInterfaceBlock(*block, binding.slot);
				}
				else if (binding.kind == Rendering::Data::DescriptorSetLayout::Kind::Texture)
				{
					// A per-view sampler: the view owns the texture, so it is declared here
					// rather than in the material's set (see EngineDescriptorSets).
					out << "\nlayout(binding = " << binding.slot << ") uniform "
						<< binding.glslType << " " << binding.name << ";\n";
				}
			}
		};

		emitSet(Rendering::Data::EngineDescriptorSets::kPerViewBindings);
		emitSet(Rendering::Data::EngineDescriptorSets::kPerRenderableBindings);
		return out.str();
	}

	/** One std140 block, generated from its description (filament's generateBufferInterfaceBlock).
	 *
	 * `binding` is the flat GL binding point the descriptor-set table gives the block. The #line
	 * directive points at the block rather than a file, the way the other generated prelude parts
	 * name themselves (`"<material inputs>"`). */
	std::string CodeGenerator::GenerateBufferInterfaceBlock(
		const Rendering::Data::BufferInterfaceBlock& p_block, uint32_t p_binding)
	{
		std::ostringstream out;
		out << "\n#line 1 \"<" << p_block.GetName() << ">\"\n"
			<< "layout(std140, binding = " << p_binding << ") uniform " << p_block.GetName() << "\n{\n";

		for (const Rendering::Data::BufferInterfaceBlock::FieldInfo& field : p_block.GetFields())
		{
			out << "    " << BlockTypeGlsl(field.type) << " " << field.name;
			if (field.IsArray())
			{
				out << "[" << field.count << "]";
			}
			out << ";\n";
		}

		out << "}";
		if (!p_block.GetInstanceName().empty())
		{
			out << " " << p_block.GetInstanceName();
		}
		out << ";\n";
		return out.str();
	}

	/** `layout(binding = N) uniform <sampler type> <name>;` per sampler (filament's
	 * generateCommonSamplers): a sampler cannot be a block member, so each is its own uniform with
	 * a fixed texture unit. */
	std::string CodeGenerator::GenerateSamplers(const SamplerBlockInfo& p_samplers)
	{
		std::ostringstream out;
		for (const SamplerInfo& sampler : p_samplers.samplers)
		{
			out << "layout(binding = " << sampler.binding << ") uniform "
				<< ParameterTypeGlsl(sampler.type) << " " << sampler.name << ";\n";
		}
		return out.str();
	}

	/** The material's parameter block (`MaterialParams`) and its samplers: the descriptors the
	 * material's entry point reads. Both are generated from the material's own layout, which
	 * LayoutParameters assigned through the same block description. */
	std::string CodeGenerator::GenerateParameters() const
	{
		std::ostringstream out;

		if (m_material.parameterBlockSize > 0)
		{
			out << GenerateBufferInterfaceBlock(
				UibGenerator::MaterialUbo(m_material.parameters),
				Rendering::Data::EngineDescriptorSets::kFirstMaterialBufferSlot);
		}

		// The per-view samplers are already declared by the prelude (CollectSamplerBlock skips
		// them), so only the material's own remaining samplers are emitted here.
		out << GenerateSamplers(CollectSamplerBlock(m_material));
		out << "\n";
		return out.str();
	}
}
