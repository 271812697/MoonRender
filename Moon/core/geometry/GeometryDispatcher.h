#pragma once
#include "core/geometry/GeometryCommand.h"

namespace MOON::Geometry
{
	/** Function-pointer table for one GeometryDriver's commands.
	 *
	 * A dispatcher contains only Execute pointers: one per asynchronous Driver API. Each entry
	 * is a thunk that casts the base-typed driver to the concrete driver, unpacks the command's
	 * arguments and calls the Driver method. CommandStream copies this table when it is
	 * constructed; recording a command copies the matching pointer into the command header. */
	struct GeometryDispatcher
	{
		using Execute = GeometryCommandBase::Execute;

#define DECL_GEOMETRY_API(methodName, paramsDecl, params) Execute methodName##_;
#include "core/geometry/GeometryDriverAPI.inc"
	};

	/** Fills a GeometryDispatcher's table for ConcreteDriver. */
	template <typename ConcreteDriver>
	struct ConcreteDispatcher
	{
		static GeometryDispatcher Make() noexcept
		{
			GeometryDispatcher dispatcher{};
#define DECL_GEOMETRY_API(methodName, paramsDecl, params) \
			dispatcher.methodName##_ = &ConcreteDispatcher::methodName;
#include "core/geometry/GeometryDriverAPI.inc"
			return dispatcher;
		}

	private:
#define DECL_GEOMETRY_API(methodName, paramsDecl, params) \
		static void methodName(GeometryDriver& p_driver, GeometryCommandBase* p_base, \
			intptr_t* p_next) noexcept \
		{ \
			using Command = GEOMETRY_COMMAND_TYPE(methodName); \
			Command::Run(&ConcreteDriver::methodName, \
				static_cast<ConcreteDriver&>(p_driver), p_base, p_next); \
		}
#include "core/geometry/GeometryDriverAPI.inc"
	};
}
