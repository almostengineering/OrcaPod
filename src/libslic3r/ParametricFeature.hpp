#pragma once

#include "libslic3r.h"
#include "Sketch.hpp"
#include "TriangleMesh.hpp"

#include <vector>
#include <memory>
#include <string>
#include <variant>
#include <functional>
#include <cstdint>

namespace Slic3r {

using FeatureId = uint32_t;
static constexpr FeatureId InvalidFeatureId = 0;

// ============================================================================
// Feature Types
// ============================================================================

enum class FeatureType : uint8_t {
    SketchFeature,
    ExtrudeFeature,
    RevolveFeature,
    // Future: SweepFeature, LoftFeature, ChamferFeature, FilletFeature
};

enum class BooleanOp : uint8_t {
    New,       // Creates new body
    Add,       // Boss/pad - union with existing
    Subtract,  // Cut/pocket - subtract from existing
    Intersect, // Intersect with existing
};

// ============================================================================
// Feature Parameter Structs
// ============================================================================

struct SketchFeatureParams {
    Sketch sketch;
};

struct ExtrudeFeatureParams {
    FeatureId   sketch_id{InvalidFeatureId}; // Reference to the sketch feature
    double      height{10.0};
    bool        symmetric{false};            // Extrude equally both directions
    bool        reverse{false};              // Extrude in negative normal direction
    BooleanOp   boolean_op{BooleanOp::New};
    double      draft_angle{0.0};            // Degrees, 0 = no draft
};

struct RevolveFeatureParams {
    FeatureId   sketch_id{InvalidFeatureId};
    Vec2d       axis_origin{0.0, 0.0};      // In sketch-plane 2D coords
    Vec2d       axis_direction{0.0, 1.0};   // In sketch-plane 2D coords
    double      angle_deg{360.0};
    int         segments{64};
    BooleanOp   boolean_op{BooleanOp::New};
};

// ============================================================================
// A single Feature node in the parametric tree
// ============================================================================

class ParametricFeature {
public:
    ParametricFeature() = default;
    ParametricFeature(FeatureId id, const std::string& name, FeatureType type)
        : m_id(id), m_name(name), m_type(type) {}

    FeatureId           id()   const { return m_id; }
    const std::string&  name() const { return m_name; }
    FeatureType         type() const { return m_type; }

    void set_name(const std::string& name) { m_name = name; }

    bool is_suppressed() const { return m_suppressed; }
    void set_suppressed(bool s) { m_suppressed = s; }

    // Access typed parameters
    SketchFeatureParams&  sketch_params()  { return std::get<SketchFeatureParams>(m_params); }
    ExtrudeFeatureParams& extrude_params() { return std::get<ExtrudeFeatureParams>(m_params); }
    RevolveFeatureParams& revolve_params() { return std::get<RevolveFeatureParams>(m_params); }

    const SketchFeatureParams&  sketch_params()  const { return std::get<SketchFeatureParams>(m_params); }
    const ExtrudeFeatureParams& extrude_params() const { return std::get<ExtrudeFeatureParams>(m_params); }
    const RevolveFeatureParams& revolve_params() const { return std::get<RevolveFeatureParams>(m_params); }

    void set_params(SketchFeatureParams&&  p) { m_params = std::move(p); }
    void set_params(ExtrudeFeatureParams&& p) { m_params = std::move(p); }
    void set_params(RevolveFeatureParams&& p) { m_params = std::move(p); }

    // Cached result mesh from evaluation
    const indexed_triangle_set& cached_mesh() const { return m_cached_mesh; }
    void set_cached_mesh(indexed_triangle_set&& mesh) { m_cached_mesh = std::move(mesh); }
    bool has_cached_mesh() const { return !m_cached_mesh.indices.empty(); }
    void invalidate_cache() { m_cached_mesh.clear(); }

private:
    FeatureId     m_id{InvalidFeatureId};
    std::string   m_name;
    FeatureType   m_type{FeatureType::SketchFeature};
    bool          m_suppressed{false};

    std::variant<SketchFeatureParams, ExtrudeFeatureParams, RevolveFeatureParams> m_params;
    indexed_triangle_set m_cached_mesh;
};

// ============================================================================
// The Feature Tree - an ordered list of parametric features
// ============================================================================

class FeatureTree {
public:
    FeatureTree() = default;

    // --- Feature management ---
    FeatureId add_sketch(const std::string& name, const SketchPlane& plane);
    FeatureId add_extrude(const std::string& name, FeatureId sketch_id,
                          double height, BooleanOp op = BooleanOp::New,
                          bool symmetric = false);
    FeatureId add_revolve(const std::string& name, FeatureId sketch_id,
                          const Vec2d& axis_origin, const Vec2d& axis_dir,
                          double angle_deg = 360.0, BooleanOp op = BooleanOp::New);

    void remove_feature(FeatureId id);
    void move_feature(FeatureId id, int new_index);

    // --- Access ---
    ParametricFeature*       get_feature(FeatureId id);
    const ParametricFeature* get_feature(FeatureId id) const;
    const std::vector<ParametricFeature>& features() const { return m_features; }
    std::vector<ParametricFeature>&       features()       { return m_features; }
    int feature_count() const { return (int)m_features.size(); }
    bool is_empty() const { return m_features.empty(); }

    // Get the sketch associated with a feature (for sketch features directly,
    // for extrude/revolve features via their sketch_id reference)
    Sketch*       get_sketch_for_feature(FeatureId id);
    const Sketch* get_sketch_for_feature(FeatureId id) const;

    // --- Evaluation ---
    // Evaluate the entire tree, producing the final mesh.
    // Caches intermediate results on each feature.
    indexed_triangle_set evaluate();

    // Invalidate all caches (forces re-evaluation)
    void invalidate_all();

    // --- State ---
    bool is_dirty() const { return m_dirty; }
    void mark_dirty() { m_dirty = true; }

private:
    std::vector<ParametricFeature> m_features;
    FeatureId                      m_next_id{1};
    bool                           m_dirty{true};

    // Evaluate a single feature and return its mesh contribution
    indexed_triangle_set evaluate_feature(ParametricFeature& feature);

    // Simple CSG: union or subtraction of meshes (placeholder using mesh merging)
    static indexed_triangle_set mesh_union(const indexed_triangle_set& a, const indexed_triangle_set& b);
    static indexed_triangle_set mesh_subtract(const indexed_triangle_set& a, const indexed_triangle_set& b);
};

} // namespace Slic3r
