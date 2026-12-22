#include "core/component/CTopoShape.h"

namespace MOON
{
	CTopoShape::CTopoShape(Part::TopoShape p_shape)
		: m_shape(std::move(p_shape))
	{
	}

	void CTopoShape::Replace(Part::TopoShape p_shape)
	{
		m_shape = std::move(p_shape);
		++m_revision;
	}
}
