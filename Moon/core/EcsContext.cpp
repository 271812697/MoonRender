#include "core/EcsContext.h"

namespace MOON
{
	EcsContext& EcsContext::Instance()
	{
		// Process-lifetime, built on first use: the feature mapping is touched while a scene
		// is being created, which is before (and independently of) the editor's services.
		static EcsContext context;
		return context;
	}
}
