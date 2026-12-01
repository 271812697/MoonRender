#pragma once
#include <set>
#include <string>
#include <vector>

#include <Rendering/Data/BufferInterfaceBlock.h>

#include "MaterialBuilder.h"
#include "SibGenerator.h"

/** The stage code generator (filament's filamat/src/shaders/CodeGenerator).
 *
 * One instance is the generator for one material: it holds the material and the MaterialInputs
 * fields its own fragment code writes, and it produces the *text* of each part of a stage - the
 * engine's blocks, the samplers, the parameters, the varyings, the attributes, the MaterialInputs
 * struct, the shading model's stack, the stage skeletons.
 *
 * What it does not decide is the order, and it never reads a file: ShaderGenerator owns both (it
 * knows which stage is being built, and it is what splices `Common/Utils.glsl` in - exactly the
 * split filament makes between its ShaderGenerator and its CodeGenerator). */
namespace Moon::Matc
{
	class CodeGenerator
	{
	public:
		CodeGenerator(const MaterialBuilder& p_material, std::set<std::string> p_writtenFields);

		// ---- the material input model ------------------------------------------------
		// Static: these read the material's source text and the field table, not the generator.

		/** The MaterialInputs fields the material's own fragment code writes. */
		static std::set<std::string> WrittenInputFields(const std::string& p_body);

		/** The MATERIAL_HAS_<define> suffixes those fields turn into, in surface-model order. */
		static std::vector<std::string> WrittenInputDefines(const std::set<std::string>& p_writtenFields);

		/** Whether those fields need a tangent frame (normal / anisotropy read it). */
		static bool NeedsTangentFrame(const std::set<std::string>& p_writtenFields);

		// ---- the parts of a stage ----------------------------------------------------

		/** The engine's blocks and the per-view samplers, in descriptor-set order: what every stage
		 * declares before its first line of material code. The blocks are generated from
		 * UibGenerator's descriptions, so there is no `.glsl` file to keep in sync. */
		std::string GenerateEnginePrelude() const;

		/** The MaterialInputs struct, its defaults and the unlit evaluateMaterial(). */
		std::string GenerateMaterialInputs() const;

		/** The varyings both stages agree on (filament's surface_varyings.glsl). */
		std::string GenerateVaryings(bool p_vertex, bool p_needsTbn) const;

		/** The material's declared vertex attributes, as layout qualifiers and HAS_ATTRIBUTE_*. */
		std::string GenerateAttributes(Stage p_stage) const;

		/** The per-material block (`MaterialParams`) and the material's samplers. */
		std::string GenerateParameters() const;

		/** The `lit` shading model's half of the fragment stage: the surface stack plus
		 * evaluateSurface()/evaluateMaterial(). */
		std::string GenerateLitSurface(bool p_skeletonStage) const;

		/** The generated vertex main (the transform the entry point is not allowed to touch). */
		std::string GenerateVertexSkeleton(bool p_hasUserVertex, bool p_needsTbn) const;

		/** The generated fragment main: initMaterial -> material() -> evaluateMaterial(). */
		std::string GenerateFragmentSkeleton() const;

		/** The `#define`s one variant is compiled with: the stage, then the pass, then the
		 * features that can change the stage's code (filament's generateDefine). */
		static std::string GenerateVariantDefines(
			const PassVariant& p_variant,
			Stage p_stage,
			const std::string& p_stageText = {});

		// ---- the pieces the block/sampler parts are built from ------------------------

		/** One std140 block declaration, generated from its description (filament's
		 * generateBufferInterfaceBlock). p_binding is the flat GL binding point the
		 * descriptor-set table gives the block. */
		static std::string GenerateBufferInterfaceBlock(
			const Rendering::Data::BufferInterfaceBlock& p_block,
			uint32_t p_binding);

		/** `layout(binding = N) uniform <sampler type> <name>;` per sampler (filament's
		 * generateCommonSamplers). */
		static std::string GenerateSamplers(const SamplerBlockInfo& p_samplers);

	private:
		const MaterialBuilder& m_material;
		std::set<std::string> m_writtenFields;
	};
}
