#pragma once
#ifdef DP_OOP_CPU

#include "OOP/Material.h"

namespace DP::OOP::Components {
/**
 * @class Renderable
 * @brief Component encapsulating mesh and material data for an entity in the OOP scene hierarchy.
 */
class Renderable {
protected:
	Graphics::Mesh m_mesh {};
	Material	  *m_pMaterial {nullptr};

public:
	Renderable(const Graphics::Mesh &mesh, Material *pMaterial) : m_mesh(mesh), m_pMaterial(pMaterial) {}

	virtual ~Renderable() = default;

	Renderable(const Renderable &)				  = delete;
	Renderable &operator=(const Renderable &)	  = delete;
	Renderable(Renderable &&) noexcept			  = default;
	Renderable &operator=(Renderable &&) noexcept = default;

	virtual void Update(float deltaTime) {}

	[[nodiscard]] const Graphics::Mesh &GetMesh() const { return m_mesh; }
	[[nodiscard]] Material			   *GetMaterial() const { return m_pMaterial; }
	void								SetMesh(const Graphics::Mesh &mesh) { m_mesh = mesh; }
	void								SetMaterial(Material *pMaterial) { m_pMaterial = pMaterial; }
};
} // namespace DP::OOP::Components
#endif
