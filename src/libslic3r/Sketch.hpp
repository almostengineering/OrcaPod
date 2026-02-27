#pragma once

#include "libslic3r.h"
#include "Point.hpp"
#include "Polygon.hpp"
#include "ExPolygon.hpp"
#include "TriangleMesh.hpp"

#include <vector>
#include <memory>
#include <string>
#include <optional>
#include <variant>
#include <cstdint>

namespace Slic3r {

// Unique ID types for sketch entities and constraints
using SketchEntityId     = uint32_t;
using SketchConstraintId = uint32_t;

static constexpr SketchEntityId     InvalidEntityId     = 0;
static constexpr SketchConstraintId InvalidConstraintId = 0;

// ============================================================================
// Sketch Entities
// ============================================================================

enum class SketchEntityType : uint8_t {
    Point,
    Line,
    Circle,
    Arc,
};

struct SketchPoint {
    Vec2d position{0.0, 0.0};
};

struct SketchLine {
    SketchEntityId start_point_id{InvalidEntityId};
    SketchEntityId end_point_id{InvalidEntityId};
};

struct SketchCircle {
    SketchEntityId center_id{InvalidEntityId};
    double         radius{10.0};
};

struct SketchArc {
    SketchEntityId center_id{InvalidEntityId};
    SketchEntityId start_id{InvalidEntityId};
    SketchEntityId end_id{InvalidEntityId};
    bool           clockwise{false};
};

struct SketchEntity {
    SketchEntityId    id{InvalidEntityId};
    std::string       name;
    SketchEntityType  type;
    std::variant<SketchPoint, SketchLine, SketchCircle, SketchArc> data;
    bool              construction{false};

    SketchPoint&       as_point()       { return std::get<SketchPoint>(data); }
    const SketchPoint& as_point() const { return std::get<SketchPoint>(data); }
    SketchLine&        as_line()        { return std::get<SketchLine>(data); }
    const SketchLine&  as_line()  const { return std::get<SketchLine>(data); }
    SketchCircle&       as_circle()       { return std::get<SketchCircle>(data); }
    const SketchCircle& as_circle() const { return std::get<SketchCircle>(data); }
    SketchArc&       as_arc()       { return std::get<SketchArc>(data); }
    const SketchArc& as_arc() const { return std::get<SketchArc>(data); }
};

// ============================================================================
// Sketch Constraints
// ============================================================================

enum class SketchConstraintType : uint8_t {
    Fixed,
    Coincident,
    Horizontal,
    Vertical,
    Parallel,
    Perpendicular,
    Equal,
    Distance,
    Angle,
    Radius,
    Tangent,
    Concentric,
    Midpoint,
    Symmetric,
};

struct SketchConstraint {
    SketchConstraintId   id{InvalidConstraintId};
    SketchConstraintType type;
    SketchEntityId       entity_a{InvalidEntityId};
    SketchEntityId       entity_b{InvalidEntityId};
    SketchEntityId       entity_c{InvalidEntityId};
    double               value{0.0};
    bool                 satisfied{false};
};

// ============================================================================
// Sketch Plane - where the sketch lives in 3D space
// ============================================================================

struct SketchPlane {
    Vec3d origin{0.0, 0.0, 0.0};
    Vec3d normal{0.0, 0.0, 1.0};
    Vec3d x_axis{1.0, 0.0, 0.0};
    Vec3d y_axis{0.0, 1.0, 0.0};

    Vec3d to_3d(const Vec2d& pt2d) const {
        return origin + pt2d.x() * x_axis + pt2d.y() * y_axis;
    }

    Vec2d to_2d(const Vec3d& pt3d) const {
        Vec3d d = pt3d - origin;
        return Vec2d(d.dot(x_axis), d.dot(y_axis));
    }

    static SketchPlane XY(double z = 0.0) { return {{0, 0, z}, {0, 0, 1}, {1, 0, 0}, {0, 1, 0}}; }
    static SketchPlane XZ(double y = 0.0) { return {{0, y, 0}, {0, 1, 0}, {1, 0, 0}, {0, 0, 1}}; }
    static SketchPlane YZ(double x = 0.0) { return {{x, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}; }
};

// ============================================================================
// The Sketch class
// ============================================================================

class Sketch {
public:
    Sketch() = default;
    explicit Sketch(const SketchPlane& plane) : m_plane(plane) {}

    // --- Entity management ---
    SketchEntityId add_point(const Vec2d& position, bool construction = false);
    SketchEntityId add_line(SketchEntityId start, SketchEntityId end, bool construction = false);
    SketchEntityId add_circle(SketchEntityId center, double radius, bool construction = false);
    SketchEntityId add_arc(SketchEntityId center, SketchEntityId start, SketchEntityId end,
                           bool clockwise = false, bool construction = false);

    // Convenience: create line with new endpoint entities
    SketchEntityId add_line(const Vec2d& start, const Vec2d& end, bool construction = false);
    // Convenience: create circle with new center entity
    SketchEntityId add_circle(const Vec2d& center, double radius, bool construction = false);

    void                           remove_entity(SketchEntityId id);
    const SketchEntity*            get_entity(SketchEntityId id) const;
    SketchEntity*                  get_entity(SketchEntityId id);
    const std::vector<SketchEntity>& entities() const { return m_entities; }

    // --- Constraint management ---
    SketchConstraintId add_constraint(SketchConstraintType type,
                                      SketchEntityId a,
                                      SketchEntityId b = InvalidEntityId,
                                      double value = 0.0);
    SketchConstraintId add_constraint_with_axis(SketchConstraintType type,
                                                SketchEntityId a,
                                                SketchEntityId b,
                                                SketchEntityId axis,
                                                double value = 0.0);
    void remove_constraint(SketchConstraintId id);
    const std::vector<SketchConstraint>& constraints() const { return m_constraints; }

    // --- Solver ---
    bool solve(int max_iterations = 50, double tolerance = 1e-8);
    int  degrees_of_freedom() const;

    // --- Profile extraction ---
    // Collects closed profiles from non-construction geometry.
    // Returns polygons in sketch-plane 2D coordinates (as Vec2d, not scaled to coord_t).
    std::vector<std::vector<Vec2d>> extract_closed_profiles() const;

    // --- Mesh generation ---
    indexed_triangle_set extrude(double height, bool symmetric = false) const;
    indexed_triangle_set revolve(const Vec2d& axis_origin, const Vec2d& axis_dir,
                                 double angle_deg = 360.0, int segments = 64) const;

    // --- Plane ---
    const SketchPlane& plane() const { return m_plane; }
    void set_plane(const SketchPlane& plane) { m_plane = plane; }

    // --- State ---
    bool is_empty() const { return m_entities.empty(); }
    void clear();

    // --- Point access helpers ---
    Vec2d get_point_position(SketchEntityId id) const;
    void  set_point_position(SketchEntityId id, const Vec2d& pos);

private:
    SketchPlane                  m_plane;
    std::vector<SketchEntity>    m_entities;
    std::vector<SketchConstraint> m_constraints;
    SketchEntityId               m_next_entity_id{1};
    SketchConstraintId           m_next_constraint_id{1};

    // Solver internals
    struct SolverState {
        // Maps entity_id -> index in parameter vector (for points: x at idx, y at idx+1)
        std::vector<std::pair<SketchEntityId, int>> point_param_map;
        // Maps entity_id -> index for circle/arc radii
        std::vector<std::pair<SketchEntityId, int>> radius_param_map;
        std::vector<double> params;
        int num_params{0};
    };
    void build_solver_state(SolverState& state) const;
    void apply_solver_state(const SolverState& state);
    int  compute_residuals(const SolverState& state, std::vector<double>& residuals) const;
    void compute_jacobian(const SolverState& state, const std::vector<double>& residuals,
                          std::vector<std::vector<double>>& jacobian) const;

    // Profile extraction helpers
    struct Edge {
        Vec2d          start, end;
        SketchEntityId entity_id;
    };
    std::vector<Edge>              collect_profile_edges() const;
    std::vector<std::vector<Vec2d>> chain_edges(const std::vector<Edge>& edges) const;

    // Triangulation helper for 2D polygon caps
    static std::vector<Vec3i32> triangulate_polygon(const std::vector<Vec2d>& polygon);

    // Mesh generation from a single closed 2D profile
    static indexed_triangle_set extrude_polygon(const std::vector<Vec2d>& profile,
                                                const SketchPlane&       plane,
                                                double height, bool symmetric);
    static indexed_triangle_set revolve_polygon(const std::vector<Vec2d>& profile,
                                                const SketchPlane&       plane,
                                                const Vec2d& axis_origin,
                                                const Vec2d& axis_dir,
                                                double angle_rad, int segments);
};

} // namespace Slic3r
