#pragma once

#include <Maths/FQuaternion.h>
#include <Maths/FVector3.h>

namespace Rendering::Entities
{
	/**
	* Non-owning view of a transform, as the rendering side needs it.
	*
	* The ECS used to hand out a `Maths::FTransform&`, which pinned the transform storage to one
	* heap object per actor. This interface is what lets that data move into a StructureOfArrays
	* column later on while the cameras/lights keep working unchanged: they only ever ask for the
	* world position/rotation and set them back.
	*
	* World position/rotation are returned by reference (the implementer stores them verbatim, and
	* Camera::GetPosition() has always returned a reference). The derived values (forward/up/right)
	* are computed, hence returned by value.
	*/
	class ITransform
	{
	public:
		virtual ~ITransform() = default;

		virtual Maths::FVector3 const& GetWorldPosition() const = 0;
		virtual Maths::FQuaternion const& GetWorldRotation() const = 0;
		virtual Maths::FVector3 GetWorldForward() const = 0;
		virtual Maths::FVector3 GetWorldUp() const = 0;
		virtual Maths::FVector3 GetWorldRight() const = 0;

		virtual void SetWorldPosition(Maths::FVector3 const& p_position) = 0;
		virtual void SetWorldRotation(Maths::FQuaternion const& p_rotation) = 0;

		/// Local (parent-relative) setters. The rendering side needs them for lights that are not
		/// driven by an actor transform (debug lights, previews).
		virtual void SetLocalPosition(Maths::FVector3 const& p_position) = 0;
		virtual void SetLocalRotation(Maths::FQuaternion const& p_rotation) = 0;
	};
}
