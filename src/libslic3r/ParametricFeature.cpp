#include "ParametricFeature.hpp"

#include <algorithm>
#include <cassert>

namespace Slic3r {

// ============================================================================
// Feature Tree - Feature Management
// ============================================================================

FeatureId FeatureTree::add_sketch(const std::string& name, const SketchPlane& plane)
{
    FeatureId id = m_next_id++;
    ParametricFeature feat(id, name, FeatureType::SketchFeature);
    SketchFeatureParams params;
    params.sketch.set_plane(plane);
    feat.set_params(std::move(params));
    m_features.push_back(std::move(feat));
    m_dirty = true;
    return id;
}

FeatureId FeatureTree::add_extrude(const std::string& name, FeatureId sketch_id,
                                   double height, BooleanOp op, bool symmetric)
{
    FeatureId id = m_next_id++;
    ParametricFeature feat(id, name, FeatureType::ExtrudeFeature);
    ExtrudeFeatureParams params;
    params.sketch_id  = sketch_id;
    params.height     = height;
    params.symmetric  = symmetric;
    params.boolean_op = op;
    feat.set_params(std::move(params));
    m_features.push_back(std::move(feat));
    m_dirty = true;
    return id;
}

FeatureId FeatureTree::add_revolve(const std::string& name, FeatureId sketch_id,
                                   const Vec2d& axis_origin, const Vec2d& axis_dir,
                                   double angle_deg, BooleanOp op)
{
    FeatureId id = m_next_id++;
    ParametricFeature feat(id, name, FeatureType::RevolveFeature);
    RevolveFeatureParams params;
    params.sketch_id      = sketch_id;
    params.axis_origin    = axis_origin;
    params.axis_direction = axis_dir;
    params.angle_deg      = angle_deg;
    params.boolean_op     = op;
    feat.set_params(std::move(params));
    m_features.push_back(std::move(feat));
    m_dirty = true;
    return id;
}

void FeatureTree::remove_feature(FeatureId id)
{
    m_features.erase(
        std::remove_if(m_features.begin(), m_features.end(),
            [id](const ParametricFeature& f) { return f.id() == id; }),
        m_features.end());
    m_dirty = true;
}

void FeatureTree::move_feature(FeatureId id, int new_index)
{
    int old_index = -1;
    for (int i = 0; i < (int)m_features.size(); ++i) {
        if (m_features[i].id() == id) {
            old_index = i;
            break;
        }
    }

    if (old_index < 0 || old_index == new_index) return;
    new_index = std::clamp(new_index, 0, (int)m_features.size() - 1);

    ParametricFeature temp = std::move(m_features[old_index]);
    m_features.erase(m_features.begin() + old_index);
    m_features.insert(m_features.begin() + new_index, std::move(temp));
    m_dirty = true;
}

ParametricFeature* FeatureTree::get_feature(FeatureId id)
{
    for (auto& f : m_features)
        if (f.id() == id) return &f;
    return nullptr;
}

const ParametricFeature* FeatureTree::get_feature(FeatureId id) const
{
    for (const auto& f : m_features)
        if (f.id() == id) return &f;
    return nullptr;
}

Sketch* FeatureTree::get_sketch_for_feature(FeatureId id)
{
    ParametricFeature* feat = get_feature(id);
    if (!feat) return nullptr;

    if (feat->type() == FeatureType::SketchFeature)
        return &feat->sketch_params().sketch;

    FeatureId sketch_id = InvalidFeatureId;
    if (feat->type() == FeatureType::ExtrudeFeature)
        sketch_id = feat->extrude_params().sketch_id;
    else if (feat->type() == FeatureType::RevolveFeature)
        sketch_id = feat->revolve_params().sketch_id;

    if (sketch_id != InvalidFeatureId) {
        ParametricFeature* sketch_feat = get_feature(sketch_id);
        if (sketch_feat && sketch_feat->type() == FeatureType::SketchFeature)
            return &sketch_feat->sketch_params().sketch;
    }

    return nullptr;
}

const Sketch* FeatureTree::get_sketch_for_feature(FeatureId id) const
{
    return const_cast<FeatureTree*>(this)->get_sketch_for_feature(id);
}

// ============================================================================
// Feature Evaluation
// ============================================================================

indexed_triangle_set FeatureTree::evaluate_feature(ParametricFeature& feature)
{
    if (feature.is_suppressed())
        return {};

    switch (feature.type()) {
    case FeatureType::SketchFeature:
        // Sketches don't produce geometry by themselves
        return {};

    case FeatureType::ExtrudeFeature: {
        const auto& params = feature.extrude_params();
        const Sketch* sketch = get_sketch_for_feature(params.sketch_id);
        if (!sketch) return {};

        double h = params.height;
        if (params.reverse) h = -h;

        auto mesh = sketch->extrude(std::abs(h), params.symmetric);

        // If reversed, flip the mesh by negating the normal direction offset
        if (params.reverse && !params.symmetric) {
            for (auto& v : mesh.vertices)
                v -= Vec3f(sketch->plane().normal.cast<float>() * float(h));
        }

        return mesh;
    }

    case FeatureType::RevolveFeature: {
        const auto& params = feature.revolve_params();
        const Sketch* sketch = get_sketch_for_feature(params.sketch_id);
        if (!sketch) return {};

        return sketch->revolve(params.axis_origin, params.axis_direction,
                               params.angle_deg, params.segments);
    }
    }

    return {};
}

indexed_triangle_set FeatureTree::evaluate()
{
    indexed_triangle_set result;

    for (auto& feature : m_features) {
        if (feature.is_suppressed()) continue;

        // Solve sketches first
        if (feature.type() == FeatureType::SketchFeature) {
            feature.sketch_params().sketch.solve();
            continue;
        }

        indexed_triangle_set feat_mesh = evaluate_feature(feature);
        feature.set_cached_mesh(indexed_triangle_set(feat_mesh)); // cache a copy

        if (feat_mesh.indices.empty()) continue;

        BooleanOp op = BooleanOp::New;
        if (feature.type() == FeatureType::ExtrudeFeature)
            op = feature.extrude_params().boolean_op;
        else if (feature.type() == FeatureType::RevolveFeature)
            op = feature.revolve_params().boolean_op;

        if (result.indices.empty() || op == BooleanOp::New) {
            result = std::move(feat_mesh);
        } else {
            switch (op) {
            case BooleanOp::Add:
                result = mesh_union(result, feat_mesh);
                break;
            case BooleanOp::Subtract:
                result = mesh_subtract(result, feat_mesh);
                break;
            case BooleanOp::Intersect:
                // TODO: Implement proper CSG intersection
                // For now, fall through to union
                result = mesh_union(result, feat_mesh);
                break;
            default:
                result = std::move(feat_mesh);
                break;
            }
        }
    }

    m_dirty = false;
    return result;
}

void FeatureTree::invalidate_all()
{
    for (auto& f : m_features)
        f.invalidate_cache();
    m_dirty = true;
}

// ============================================================================
// Simple CSG Operations (placeholder - mesh merging)
// ============================================================================

indexed_triangle_set FeatureTree::mesh_union(const indexed_triangle_set& a,
                                             const indexed_triangle_set& b)
{
    // Simple mesh merge (not true CSG - just combines both meshes)
    // For proper boolean operations, this should use CGAL or libigl.
    // This placeholder is sufficient for initial feature tree development.
    indexed_triangle_set result;

    result.vertices = a.vertices;
    result.indices  = a.indices;

    int offset = (int)result.vertices.size();
    result.vertices.insert(result.vertices.end(), b.vertices.begin(), b.vertices.end());
    for (const auto& face : b.indices)
        result.indices.emplace_back(face(0) + offset, face(1) + offset, face(2) + offset);

    return result;
}

indexed_triangle_set FeatureTree::mesh_subtract(const indexed_triangle_set& a,
                                                const indexed_triangle_set& b)
{
    // Placeholder: for true CSG subtraction, integrate with CGAL/libigl.
    // For now, just return mesh A (the tool mesh B is ignored).
    // This will be replaced with proper boolean operations.
    (void)b;
    return a;
}

} // namespace Slic3r
