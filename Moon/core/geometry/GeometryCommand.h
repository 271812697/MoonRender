#pragma once
#include "core/geometry/GeometryDriver.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <tuple>
#include <type_traits>
#include <utility>

namespace MOON::Geometry
{
	/** One recorded geometry command: the execution function pointer copied from the Dispatcher
	 * plus the method's arguments stored behind it in the ring. `Run` invokes the function and
	 * returns the next command using the offset that function wrote, exactly like Filament's
	 * CommandBase. No vtable, no opcode switch. */
	class GeometryCommandBase
	{
	public:
		using Execute = void (*)(GeometryDriver& p_driver, GeometryCommandBase* p_command, intptr_t* p_next);

		static constexpr size_t Align(size_t p_size)
		{
			constexpr size_t alignment = alignof(std::max_align_t);
			return (p_size + alignment - 1) & ~(alignment - 1);
		}

		GeometryCommandBase* Run(GeometryDriver& p_driver)
		{
			intptr_t next = 0;
			m_execute(p_driver, this, &next);
			return reinterpret_cast<GeometryCommandBase*>(reinterpret_cast<intptr_t>(this) + next);
		}

	protected:
		constexpr explicit GeometryCommandBase(Execute p_execute) noexcept : m_execute(p_execute) {}

	private:
		Execute m_execute;
	};

	/** CommandType is specialised on a pointer-to-member of GeometryDriver so the parameter
	 * types of the method are known at compile time. The command stores those arguments by value;
	 * the actual call is made by the Dispatcher thunk through Command::Run. */
	template <typename... ARGS>
	struct GeometryCommandType;

	template <typename... ARGS>
	struct GeometryCommandType<void (GeometryDriver::*)(ARGS...)>
	{
		template <void (GeometryDriver::*METHOD)(ARGS...)>
		class Command : public GeometryCommandBase
		{
			using SavedArguments = std::tuple<std::remove_cv_t<std::remove_reference_t<ARGS>>...>;

		public:
			template <typename... A>
			explicit Command(Execute p_execute, A&&... p_arguments) noexcept
				: GeometryCommandBase(p_execute), m_arguments(std::forward<A>(p_arguments)...)
			{
			}

			static void* operator new(size_t, void* p_where) noexcept { return p_where; }
			static void operator delete(void*, void*) noexcept {}

			template <typename Method, typename ConcreteDriver>
			static void Run(Method p_method, ConcreteDriver& p_driver,
				GeometryCommandBase* p_base, intptr_t* p_next) noexcept
			{
				Command* self = static_cast<Command*>(p_base);
				*p_next = static_cast<intptr_t>(GeometryCommandBase::Align(sizeof(Command)));
				try
				{
					Invoke(p_method, p_driver, std::move(self->m_arguments),
						std::index_sequence_for<ARGS...>{});
				}
				catch (...)
				{
					// GeometryDriver methods catch what user code throws and complete their
					// result slots; reaching here means a driver bug, not a modelling failure.
					std::fprintf(stderr, "[Geometry] a command body let an exception escape\n");
					std::fflush(stderr);
				}
				self->~Command();
			}

		private:
			template <typename Method, typename ConcreteDriver, typename Tuple, size_t... I>
			static void Invoke(Method p_method, ConcreteDriver& p_driver, Tuple&& p_arguments,
				std::index_sequence<I...>)
			{
				(p_driver.*p_method)(std::get<I>(std::forward<Tuple>(p_arguments))...);
			}

			SavedArguments m_arguments;
		};
	};

#define GEOMETRY_COMMAND_TYPE(method) \
	GeometryCommandType<decltype(&GeometryDriver::method)>::Command<&GeometryDriver::method>
}
