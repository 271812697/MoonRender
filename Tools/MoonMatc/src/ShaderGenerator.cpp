// The stage generator: see ShaderGenerator.h. The order a stage is assembled in lives here; the
// text of each part comes from CodeGenerator (filament splits its ShaderGenerator the same way).

#include "ShaderGenerator.h"

#include <algorithm>
#include <cctype>
#include <regex>
#include <sstream>
#include <string>

#include "CodeGenerator.h"
#include "FileUtils.h"
#include "Includes.h"
#include "TextUtils.h"

namespace Moon::Matc
{
	ShaderGenerator::ShaderGenerator(
		const MaterialBuilder& p_material,
		std::set<std::string> p_writtenFields,
		std::string p_fileName,
		std::vector<std::string> p_includeDirs,
		IncludeResolver p_includeResolver)
		: m_material(p_material)
		, m_writtenFields(std::move(p_writtenFields))
		, m_fileName(std::move(p_fileName))
		, m_includeDirs(std::move(p_includeDirs))
		, m_includeResolver(std::move(p_includeResolver))
		, m_code(p_material, m_writtenFields)
	{
		m_prelude = BuildPrelude();
	}

	/** The prelude: the engine's blocks and samplers from their descriptions, the shared utilities
	 * spliced in from their file, and the material input model. */
	std::string ShaderGenerator::BuildPrelude() const
	{
		std::string prelude = m_code.GenerateEnginePrelude();
		AppendFile(prelude, "Common/Utils.glsl");
		prelude += "\n#line 1 \"<material inputs>\"\n" + m_code.GenerateMaterialInputs();
		return prelude;
	}

	void ShaderGenerator::AppendFile(std::string& p_out, const std::string& p_relative) const
	{
		std::string content;
		bool found = false;
		if (m_includeResolver)
		{
			std::string origin;
			found = m_includeResolver(p_relative, content, origin);
		}
		if (!found)
		{
			for (const std::string& dir : m_includeDirs)
			{
				content = ReadFile((std::filesystem::path(dir) / p_relative).string(), found);
				if (found)
				{
					break;
				}
			}
		}
		if (found)
		{
			p_out += "\n#line 1 \"" + p_relative + "\"\n" + content + "\n";
		}
	}

	/** The material input model lives in CodeGenerator (it is what the struct is generated from);
	 * these are the public names the rest of the tool has always used. */
	std::set<std::string> ShaderGenerator::WrittenInputFields(const std::string& p_body)
	{
		return CodeGenerator::WrittenInputFields(p_body);
	}

	std::vector<std::string> ShaderGenerator::WrittenInputDefines(const std::set<std::string>& p_writtenFields)
	{
		return CodeGenerator::WrittenInputDefines(p_writtenFields);
	}

	bool ShaderGenerator::NeedsTangentFrame(const std::set<std::string>& p_writtenFields)
	{
		return CodeGenerator::NeedsTangentFrame(p_writtenFields);
	}

	std::string ShaderGenerator::VariantDefines(const PassVariant& p_variant, Stage p_stage, const std::string& p_stageText) const
	{
		return CodeGenerator::GenerateVariantDefines(p_variant, p_stage, p_stageText);
	}
	int ShaderGenerator::GeometryGuardFeature(const std::string& p_body, std::string& p_feature)
	{
		std::istringstream stream(p_body);
		std::string line;
		while (std::getline(stream, line))
		{
			const std::string trimmed = Trim(line);
			if (trimmed.empty())
			{
				continue;
			}
			if (!trimmed.starts_with("#if"))
			{
				return 0;
			}

			bool negated = false;
			std::string condition;
			if (trimmed.starts_with("#ifdef ") || trimmed.starts_with("#ifndef "))
			{
				negated = trimmed.starts_with("#ifndef ");
				condition = Trim(trimmed.substr(7));
			}
			else if (trimmed.starts_with("#if "))
			{
				condition = Trim(trimmed.substr(4));
				if (condition.starts_with("!"))
				{
					negated = true;
					condition = Trim(condition.substr(1));
				}
				if (condition.starts_with("defined"))
				{
					condition = Trim(condition.substr(7));
					if (!condition.empty() && condition.front() == '(')
					{
						condition = Trim(condition.substr(1));
					}
				}
			}
			else
			{
				return 0;
			}

			// A guard this helper understands is exactly one identifier, nothing after it.
			std::string name;
			for (const char c : condition)
			{
				if (std::isalnum(static_cast<unsigned char>(c)) || c == '_') { name += c; }
				else { break; }
			}
			if (name.empty() || Trim(condition.substr(name.size())) != ")" && !Trim(condition.substr(name.size())).empty())
			{
				return 0;
			}
			if (name.starts_with("defined") || name.starts_with("GL_") || name.starts_with("MOON_"))
			{
				// Not one of the material's own features.
				return 0;
			}

			p_feature = name;
			return negated ? -1 : 1;
		}
		return 0;
	}

	bool ShaderGenerator::GuardWrapsBlock(const std::string& p_body)
	{
		std::istringstream stream(p_body);
		std::string line;
		int depth = 0;
		bool opened = false;
		std::string rest;
		while (std::getline(stream, line))
		{
			const std::string trimmed = Trim(line);
			if (!opened)
			{
				if (trimmed.starts_with("#if")) { opened = true; depth = 1; }
				else if (!trimmed.empty()) { return false; }
				continue;
			}
			if (trimmed.starts_with("#if")) { ++depth; }
			else if (trimmed.starts_with("#endif"))
			{
				if (--depth == 0)
				{
					// Everything after the closing #endif must be whitespace.
					std::string tail;
					std::getline(stream, tail, '\0');
					return Trim(tail).empty();
				}
			}
		}
		return false;
	}

	bool ShaderGenerator::WantsGeometryStage(const PassVariant& p_variant) const
	{
		std::string feature;
		const int sense = GeometryGuardFeature(m_material.geometryBody, feature);
		if (sense == 0 || !GuardWrapsBlock(m_material.geometryBody))
		{
			return true;
		}
		const bool present = p_variant.features.contains(feature);
		return sense > 0 ? present : !present;
	}

	bool ShaderGenerator::DefinesMain(const std::string& p_body)
	{
		size_t at = 0;
		while ((at = p_body.find("void", at)) != std::string::npos)
		{
			size_t i = at + 4;
			while (i < p_body.size() && std::isspace(static_cast<unsigned char>(p_body[i]))) { ++i; }
			if (p_body.compare(i, 4, "main") == 0)
			{
				i += 4;
				while (i < p_body.size() && std::isspace(static_cast<unsigned char>(p_body[i]))) { ++i; }
				if (i < p_body.size() && p_body[i] == '(')
				{
					return true;
				}
			}
			at += 4;
		}
		return false;
	}

	std::vector<VertexAttribute> ShaderGenerator::CollectVertexAttributes(const std::string& p_stageText)
	{
		static const std::regex kAttribute(
			R"(layout\s*\(\s*location\s*=\s*([0-9]+)\s*\)\s*in\s+([A-Za-z0-9_]+)\s+([A-Za-z0-9_]+))");

		std::vector<VertexAttribute> attributes;
		for (std::sregex_iterator it(p_stageText.begin(), p_stageText.end(), kAttribute), end; it != end; ++it)
		{
			VertexAttribute attribute;
			attribute.location = static_cast<uint32_t>(std::stoul((*it)[1].str()));
			attribute.glslType = (*it)[2].str();
			attribute.name = (*it)[3].str();
			const bool known = std::ranges::any_of(attributes, [&attribute](const VertexAttribute& p_existing) {
				return p_existing.location == attribute.location;
			});
			if (!known)
			{
				attributes.push_back(std::move(attribute));
			}
		}
		std::ranges::sort(attributes, {}, &VertexAttribute::location);
		return attributes;
	}

	std::string ShaderGenerator::Build(Stage p_stage, const PassVariant& p_variant, bool p_shared)
	{
		m_error.clear();

		const std::string& body = p_stage == Stage::Vertex ? m_material.vertexBody
			: p_stage == Stage::Fragment ? m_material.fragmentBody
			: m_material.geometryBody;
		const uint32_t entryLine = p_stage == Stage::Vertex ? m_material.vertexEntryLine
			: p_stage == Stage::Fragment ? m_material.fragmentEntryLine
			: m_material.geometryEntryLine;
		const bool rawStage = p_stage == Stage::Geometry || DefinesMain(body);
		const bool needsTbn = NeedsTangentFrame(m_writtenFields);

		std::ostringstream out;
		out << "#version 450 core\n"
			// The #line directives below carry a file name, which is an extension (filament
			// enables it the same way, see its CodeGenerator.cpp). Without it glslang rejects
			// the directive outright, so the build-time validation could not read what we
			// generate; drivers accept the form either way.
			<< "#extension GL_GOOGLE_cpp_style_line_directive : enable\n"
			<< "// generated by MoonMatc from " << m_fileName << ", stage " << StageName(p_stage) << '\n';
		if (p_shared)
		{
			out << kDefinesPlaceholder << '\n';
		}
		else
		{
			out << "// pass '" << p_variant.pass << "', " << p_variant.features.size()
				<< " feature(s)\n"
				<< VariantDefines(p_variant, p_stage);
		}
		out << m_prelude;
		if (!rawStage)
		{
			out << m_code.GenerateVaryings(p_stage == Stage::Vertex, needsTbn);
		}
		out << m_code.GenerateAttributes(p_stage);
		out << m_code.GenerateParameters();

		// A lit surface's fragment stage carries the shading model's code. Where it goes matters:
		//
		//  - a skeleton stage gets the whole prelude (surface stack + `evaluateMaterial`) here,
		//    before its `material()` block. Nothing in a material block may change what the
		//    prelude compiles to - `#define`s there are the material's own business;
		//  - a raw stage *is* `main()`, so it needs `evaluateSurface` declared before it. But the
		//    material block may start with `#define VARIANT_HAS_DIRECTIONAL_LIGHTING` (the CAD
		//    material did exactly that), and the surface stack tests those with `#if` at include
		//    time. Emitting the stack before the body therefore compiled both light cases out and
		//    the surface came out black. So for a raw stage: a prototype before the body, the
		//    prelude itself after it.
		const bool litSurface = p_stage == Stage::Fragment
			&& m_material.shadingModel != "unlit" && m_material.domain == "surface";
		if (litSurface)
		{
			if (rawStage)
			{
				out << "\n#line 1 \"<lit surface>\"\n"
					<< "vec4 evaluateSurface(MaterialInputs m, vec3 fragPos, vec3 geometricNormal,\n"
					<< "    vec3 shadingNormal, vec3 clearCoatNormal, vec3 v);\n";
			}
			else
			{
				out << m_code.GenerateLitSurface(true);
			}
		}

		out << "\n#line " << entryLine << " \"" << m_fileName << "\"\n"
			<< body
			<< "\n#line 1 \"<generated>\"\n";
		if (litSurface && rawStage)
		{
			out << m_code.GenerateLitSurface(false);
		}
		if (!rawStage)
		{
			if (p_stage == Stage::Vertex)
			{
				out << m_code.GenerateVertexSkeleton(!m_material.vertexBody.empty(), needsTbn);
			}
			else
			{
				out << m_code.GenerateFragmentSkeleton();
			}
		}

		// The material's own #includes are expanded here, into the stage that is about to be
		// compiled - there is no runtime pass left to do it once it is a package.
		std::set<std::string> visited;
		std::string expanded;
		if (!ExpandIncludes(out.str(), m_includeDirs, m_includeResolver, m_fileName, visited, expanded, m_error))
		{
			return {};
		}
		return expanded;
	}
}
