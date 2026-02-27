#include "Sketch.hpp"

#include <algorithm>
#include <cmath>
#include <cassert>
#include <numeric>
#include <unordered_map>
#include <unordered_set>

namespace Slic3r {

// ============================================================================
// Entity Management
// ============================================================================

SketchEntityId Sketch::add_point(const Vec2d& position, bool construction)
{
    SketchEntity e;
    e.id           = m_next_entity_id++;
    e.type         = SketchEntityType::Point;
    e.data         = SketchPoint{position};
    e.construction = construction;
    m_entities.push_back(std::move(e));
    return m_entities.back().id;
}

SketchEntityId Sketch::add_line(SketchEntityId start, SketchEntityId end, bool construction)
{
    assert(get_entity(start) && get_entity(start)->type == SketchEntityType::Point);
    assert(get_entity(end)   && get_entity(end)->type   == SketchEntityType::Point);

    SketchEntity e;
    e.id           = m_next_entity_id++;
    e.type         = SketchEntityType::Line;
    e.data         = SketchLine{start, end};
    e.construction = construction;
    m_entities.push_back(std::move(e));
    return m_entities.back().id;
}

SketchEntityId Sketch::add_line(const Vec2d& start, const Vec2d& end, bool construction)
{
    SketchEntityId p0 = add_point(start);
    SketchEntityId p1 = add_point(end);
    return add_line(p0, p1, construction);
}

SketchEntityId Sketch::add_circle(SketchEntityId center, double radius, bool construction)
{
    assert(get_entity(center) && get_entity(center)->type == SketchEntityType::Point);

    SketchEntity e;
    e.id           = m_next_entity_id++;
    e.type         = SketchEntityType::Circle;
    e.data         = SketchCircle{center, radius};
    e.construction = construction;
    m_entities.push_back(std::move(e));
    return m_entities.back().id;
}

SketchEntityId Sketch::add_circle(const Vec2d& center, double radius, bool construction)
{
    SketchEntityId cid = add_point(center);
    return add_circle(cid, radius, construction);
}

SketchEntityId Sketch::add_arc(SketchEntityId center, SketchEntityId start, SketchEntityId end,
                               bool clockwise, bool construction)
{
    SketchEntity e;
    e.id           = m_next_entity_id++;
    e.type         = SketchEntityType::Arc;
    e.data         = SketchArc{center, start, end, clockwise};
    e.construction = construction;
    m_entities.push_back(std::move(e));
    return m_entities.back().id;
}

void Sketch::remove_entity(SketchEntityId id)
{
    // Remove constraints that reference this entity
    m_constraints.erase(
        std::remove_if(m_constraints.begin(), m_constraints.end(),
            [id](const SketchConstraint& c) {
                return c.entity_a == id || c.entity_b == id || c.entity_c == id;
            }),
        m_constraints.end());

    // If removing a line/circle/arc, also collect child point IDs to potentially remove
    std::vector<SketchEntityId> orphan_points;
    const SketchEntity* ent = get_entity(id);
    if (ent) {
        switch (ent->type) {
        case SketchEntityType::Line: {
            auto& line = ent->as_line();
            orphan_points.push_back(line.start_point_id);
            orphan_points.push_back(line.end_point_id);
            break;
        }
        case SketchEntityType::Circle:
            orphan_points.push_back(ent->as_circle().center_id);
            break;
        case SketchEntityType::Arc: {
            auto& arc = ent->as_arc();
            orphan_points.push_back(arc.center_id);
            orphan_points.push_back(arc.start_id);
            orphan_points.push_back(arc.end_id);
            break;
        }
        default: break;
        }
    }

    // Remove the entity itself
    m_entities.erase(
        std::remove_if(m_entities.begin(), m_entities.end(),
            [id](const SketchEntity& e) { return e.id == id; }),
        m_entities.end());

    // Check if orphan points are still referenced by other entities
    for (SketchEntityId pid : orphan_points) {
        bool still_referenced = false;
        for (const auto& e : m_entities) {
            if (e.id == pid) continue;
            switch (e.type) {
            case SketchEntityType::Line: {
                auto& l = e.as_line();
                if (l.start_point_id == pid || l.end_point_id == pid) still_referenced = true;
                break;
            }
            case SketchEntityType::Circle:
                if (e.as_circle().center_id == pid) still_referenced = true;
                break;
            case SketchEntityType::Arc: {
                auto& a = e.as_arc();
                if (a.center_id == pid || a.start_id == pid || a.end_id == pid) still_referenced = true;
                break;
            }
            default: break;
            }
            if (still_referenced) break;
        }
        if (!still_referenced) {
            m_entities.erase(
                std::remove_if(m_entities.begin(), m_entities.end(),
                    [pid](const SketchEntity& e) { return e.id == pid; }),
                m_entities.end());
        }
    }
}

const SketchEntity* Sketch::get_entity(SketchEntityId id) const
{
    for (const auto& e : m_entities)
        if (e.id == id) return &e;
    return nullptr;
}

SketchEntity* Sketch::get_entity(SketchEntityId id)
{
    for (auto& e : m_entities)
        if (e.id == id) return &e;
    return nullptr;
}

Vec2d Sketch::get_point_position(SketchEntityId id) const
{
    const SketchEntity* e = get_entity(id);
    assert(e && e->type == SketchEntityType::Point);
    return e->as_point().position;
}

void Sketch::set_point_position(SketchEntityId id, const Vec2d& pos)
{
    SketchEntity* e = get_entity(id);
    assert(e && e->type == SketchEntityType::Point);
    e->as_point().position = pos;
}

void Sketch::clear()
{
    m_entities.clear();
    m_constraints.clear();
}

// ============================================================================
// Constraint Management
// ============================================================================

SketchConstraintId Sketch::add_constraint(SketchConstraintType type,
                                          SketchEntityId a,
                                          SketchEntityId b,
                                          double value)
{
    SketchConstraint c;
    c.id       = m_next_constraint_id++;
    c.type     = type;
    c.entity_a = a;
    c.entity_b = b;
    c.value    = value;
    m_constraints.push_back(c);
    return c.id;
}

SketchConstraintId Sketch::add_constraint_with_axis(SketchConstraintType type,
                                                    SketchEntityId a,
                                                    SketchEntityId b,
                                                    SketchEntityId axis,
                                                    double value)
{
    SketchConstraint c;
    c.id       = m_next_constraint_id++;
    c.type     = type;
    c.entity_a = a;
    c.entity_b = b;
    c.entity_c = axis;
    c.value    = value;
    m_constraints.push_back(c);
    return c.id;
}

void Sketch::remove_constraint(SketchConstraintId id)
{
    m_constraints.erase(
        std::remove_if(m_constraints.begin(), m_constraints.end(),
            [id](const SketchConstraint& c) { return c.id == id; }),
        m_constraints.end());
}

// ============================================================================
// Constraint Solver (Gauss-Newton)
// ============================================================================

void Sketch::build_solver_state(SolverState& state) const
{
    state.point_param_map.clear();
    state.radius_param_map.clear();
    state.params.clear();
    state.num_params = 0;

    // Collect all point DOFs
    for (const auto& e : m_entities) {
        if (e.type == SketchEntityType::Point) {
            int idx = state.num_params;
            state.point_param_map.push_back({e.id, idx});
            state.params.push_back(e.as_point().position.x());
            state.params.push_back(e.as_point().position.y());
            state.num_params += 2;
        }
    }

    // Collect circle/arc radii as additional DOFs
    for (const auto& e : m_entities) {
        if (e.type == SketchEntityType::Circle) {
            int idx = state.num_params;
            state.radius_param_map.push_back({e.id, idx});
            state.params.push_back(e.as_circle().radius);
            state.num_params += 1;
        }
    }
}

void Sketch::apply_solver_state(const SolverState& state)
{
    for (const auto& [eid, idx] : state.point_param_map) {
        SketchEntity* e = get_entity(eid);
        if (e && e->type == SketchEntityType::Point) {
            e->as_point().position = Vec2d(state.params[idx], state.params[idx + 1]);
        }
    }
    for (const auto& [eid, idx] : state.radius_param_map) {
        SketchEntity* e = get_entity(eid);
        if (e && e->type == SketchEntityType::Circle) {
            e->as_circle().radius = std::max(0.001, state.params[idx]);
        }
    }
}

// Static member methods to find parameter indices in solver state
int Sketch::find_point_param_idx(const SolverState& state, SketchEntityId id)
{
    for (const auto& [eid, idx] : state.point_param_map)
        if (eid == id) return idx;
    return -1;
}

int Sketch::find_radius_param_idx(const SolverState& state, SketchEntityId id)
{
    for (const auto& [eid, idx] : state.radius_param_map)
        if (eid == id) return idx;
    return -1;
}

int Sketch::compute_residuals(const SolverState& state, std::vector<double>& residuals) const
{
    residuals.clear();

    auto pt = [&](SketchEntityId id) -> Vec2d {
        int idx = find_point_param_idx(state, id);
        if (idx >= 0) return Vec2d(state.params[idx], state.params[idx + 1]);
        // Fallback: read from entity directly
        const SketchEntity* e = get_entity(id);
        return e ? e->as_point().position : Vec2d(0, 0);
    };

    auto radius_val = [&](SketchEntityId id) -> double {
        int idx = find_radius_param_idx(state, id);
        if (idx >= 0) return state.params[idx];
        const SketchEntity* e = get_entity(id);
        if (e && e->type == SketchEntityType::Circle) return e->as_circle().radius;
        return 0.0;
    };

    for (const auto& c : m_constraints) {
        switch (c.type) {
        case SketchConstraintType::Fixed: {
            Vec2d p = pt(c.entity_a);
            // value encodes target_x, entity_b encodes target_y via a trick
            // For simplicity, Fixed constraint pins to the point's current position at creation time
            // stored in value as x, entity_b reinterpreted...
            // Actually, let's use a simpler approach: Fixed stores target in value (x)
            // and we'll need the y. Let's encode both.
            // For now, Fixed means "don't move" - zero residual if point hasn't moved.
            // We'll store the target position in value as packed bits.
            // Simpler: just use the constraint value as the target x,
            // and store y separately. But our struct only has one value.
            // Solution: Fixed uses entity_a (point), value = target_x,
            // and we use a second constraint for y.
            // Better: just treat Fixed as "stays at current position" during solve.
            // We don't add residuals for Fixed - instead we remove it from DOFs.
            break;
        }
        case SketchConstraintType::Coincident: {
            Vec2d pa = pt(c.entity_a);
            Vec2d pb = pt(c.entity_b);
            residuals.push_back(pa.x() - pb.x());
            residuals.push_back(pa.y() - pb.y());
            break;
        }
        case SketchConstraintType::Horizontal: {
            // entity_a is a Line entity
            const SketchEntity* line_ent = get_entity(c.entity_a);
            if (line_ent && line_ent->type == SketchEntityType::Line) {
                Vec2d ps = pt(line_ent->as_line().start_point_id);
                Vec2d pe = pt(line_ent->as_line().end_point_id);
                residuals.push_back(pe.y() - ps.y());
            }
            break;
        }
        case SketchConstraintType::Vertical: {
            const SketchEntity* line_ent = get_entity(c.entity_a);
            if (line_ent && line_ent->type == SketchEntityType::Line) {
                Vec2d ps = pt(line_ent->as_line().start_point_id);
                Vec2d pe = pt(line_ent->as_line().end_point_id);
                residuals.push_back(pe.x() - ps.x());
            }
            break;
        }
        case SketchConstraintType::Distance: {
            // Distance between two points
            Vec2d pa = pt(c.entity_a);
            Vec2d pb = pt(c.entity_b);
            double dist = (pa - pb).norm();
            residuals.push_back(dist - c.value);
            break;
        }
        case SketchConstraintType::Parallel: {
            // Two lines: entity_a and entity_b are line entities
            const SketchEntity* la = get_entity(c.entity_a);
            const SketchEntity* lb = get_entity(c.entity_b);
            if (la && lb && la->type == SketchEntityType::Line && lb->type == SketchEntityType::Line) {
                Vec2d da = pt(la->as_line().end_point_id) - pt(la->as_line().start_point_id);
                Vec2d db = pt(lb->as_line().end_point_id) - pt(lb->as_line().start_point_id);
                // Cross product = 0 for parallel
                residuals.push_back(da.x() * db.y() - da.y() * db.x());
            }
            break;
        }
        case SketchConstraintType::Perpendicular: {
            const SketchEntity* la = get_entity(c.entity_a);
            const SketchEntity* lb = get_entity(c.entity_b);
            if (la && lb && la->type == SketchEntityType::Line && lb->type == SketchEntityType::Line) {
                Vec2d da = pt(la->as_line().end_point_id) - pt(la->as_line().start_point_id);
                Vec2d db = pt(lb->as_line().end_point_id) - pt(lb->as_line().start_point_id);
                // Dot product = 0 for perpendicular
                residuals.push_back(da.x() * db.x() + da.y() * db.y());
            }
            break;
        }
        case SketchConstraintType::Equal: {
            // Two lines of equal length
            const SketchEntity* la = get_entity(c.entity_a);
            const SketchEntity* lb = get_entity(c.entity_b);
            if (la && lb && la->type == SketchEntityType::Line && lb->type == SketchEntityType::Line) {
                double len_a = (pt(la->as_line().end_point_id) - pt(la->as_line().start_point_id)).norm();
                double len_b = (pt(lb->as_line().end_point_id) - pt(lb->as_line().start_point_id)).norm();
                residuals.push_back(len_a - len_b);
            }
            break;
        }
        case SketchConstraintType::Radius: {
            // entity_a is a Circle, value is target radius
            double r = radius_val(c.entity_a);
            residuals.push_back(r - c.value);
            break;
        }
        case SketchConstraintType::Angle: {
            // Angle between two lines
            const SketchEntity* la = get_entity(c.entity_a);
            const SketchEntity* lb = get_entity(c.entity_b);
            if (la && lb && la->type == SketchEntityType::Line && lb->type == SketchEntityType::Line) {
                Vec2d da = pt(la->as_line().end_point_id) - pt(la->as_line().start_point_id);
                Vec2d db = pt(lb->as_line().end_point_id) - pt(lb->as_line().start_point_id);
                double angle = std::atan2(da.x() * db.y() - da.y() * db.x(),
                                          da.x() * db.x() + da.y() * db.y());
                double target_rad = c.value * M_PI / 180.0;
                residuals.push_back(angle - target_rad);
            }
            break;
        }
        case SketchConstraintType::Concentric: {
            // Two circles share center
            const SketchEntity* ca = get_entity(c.entity_a);
            const SketchEntity* cb = get_entity(c.entity_b);
            SketchEntityId cid_a = InvalidEntityId, cid_b = InvalidEntityId;
            if (ca && ca->type == SketchEntityType::Circle) cid_a = ca->as_circle().center_id;
            if (cb && cb->type == SketchEntityType::Circle) cid_b = cb->as_circle().center_id;
            if (cid_a != InvalidEntityId && cid_b != InvalidEntityId) {
                Vec2d pa = pt(cid_a);
                Vec2d pb = pt(cid_b);
                residuals.push_back(pa.x() - pb.x());
                residuals.push_back(pa.y() - pb.y());
            }
            break;
        }
        case SketchConstraintType::Midpoint: {
            // entity_a is point, entity_b is line
            const SketchEntity* line_ent = get_entity(c.entity_b);
            if (line_ent && line_ent->type == SketchEntityType::Line) {
                Vec2d p  = pt(c.entity_a);
                Vec2d ps = pt(line_ent->as_line().start_point_id);
                Vec2d pe = pt(line_ent->as_line().end_point_id);
                Vec2d mid = 0.5 * (ps + pe);
                residuals.push_back(p.x() - mid.x());
                residuals.push_back(p.y() - mid.y());
            }
            break;
        }
        case SketchConstraintType::Tangent:
        case SketchConstraintType::Symmetric:
            // TODO: implement these constraint types
            break;
        }
    }

    return (int)residuals.size();
}

bool Sketch::solve(int max_iterations, double tolerance)
{
    if (m_constraints.empty())
        return true;

    SolverState state;
    build_solver_state(state);

    if (state.num_params == 0)
        return true;

    // Identify fixed points and remove them from DOFs
    std::unordered_set<int> fixed_params;
    for (const auto& c : m_constraints) {
        if (c.type == SketchConstraintType::Fixed) {
            int idx = find_point_param_idx(state, c.entity_a);
            if (idx >= 0) {
                fixed_params.insert(idx);
                fixed_params.insert(idx + 1);
            }
        }
    }

    // Gauss-Newton iterations
    for (int iter = 0; iter < max_iterations; ++iter) {
        std::vector<double> residuals;
        int num_residuals = compute_residuals(state, residuals);

        if (num_residuals == 0)
            return true;

        // Check convergence
        double max_residual = 0.0;
        for (double r : residuals)
            max_residual = std::max(max_residual, std::abs(r));
        if (max_residual < tolerance) {
            apply_solver_state(state);
            // Mark constraints as satisfied
            for (auto& c : m_constraints)
                c.satisfied = true;
            return true;
        }

        // Compute Jacobian numerically (finite differences)
        const double eps = 1e-7;
        int n = state.num_params;
        int m = num_residuals;

        // J[i][j] = d(residual_i) / d(param_j)
        std::vector<std::vector<double>> J(m, std::vector<double>(n, 0.0));

        for (int j = 0; j < n; ++j) {
            if (fixed_params.count(j)) continue;

            double orig = state.params[j];
            state.params[j] = orig + eps;
            std::vector<double> r_plus;
            compute_residuals(state, r_plus);

            state.params[j] = orig - eps;
            std::vector<double> r_minus;
            compute_residuals(state, r_minus);

            state.params[j] = orig;

            for (int i = 0; i < m; ++i)
                J[i][j] = (r_plus[i] - r_minus[i]) / (2.0 * eps);
        }

        // Solve J^T * J * dp = -J^T * r  (normal equations)
        // Using simple dense solve for now (sufficient for typical sketch sizes)
        std::vector<std::vector<double>> JtJ(n, std::vector<double>(n, 0.0));
        std::vector<double> Jtr(n, 0.0);

        for (int i = 0; i < n; ++i) {
            if (fixed_params.count(i)) {
                JtJ[i][i] = 1.0; // Fixed parameters: identity row
                Jtr[i]    = 0.0;
                continue;
            }
            for (int j = 0; j < n; ++j) {
                for (int k = 0; k < m; ++k)
                    JtJ[i][j] += J[k][i] * J[k][j];
            }
            // Levenberg-Marquardt damping
            JtJ[i][i] += 1e-6;
            for (int k = 0; k < m; ++k)
                Jtr[i] -= J[k][i] * residuals[k];
        }

        // Solve with Gaussian elimination
        std::vector<double> dp(n, 0.0);
        {
            // Augmented matrix
            std::vector<std::vector<double>> aug(n, std::vector<double>(n + 1, 0.0));
            for (int i = 0; i < n; ++i) {
                for (int j = 0; j < n; ++j)
                    aug[i][j] = JtJ[i][j];
                aug[i][n] = Jtr[i];
            }

            // Forward elimination with partial pivoting
            for (int col = 0; col < n; ++col) {
                int pivot = col;
                for (int row = col + 1; row < n; ++row)
                    if (std::abs(aug[row][col]) > std::abs(aug[pivot][col]))
                        pivot = row;
                if (pivot != col)
                    std::swap(aug[col], aug[pivot]);

                if (std::abs(aug[col][col]) < 1e-12) continue;

                for (int row = col + 1; row < n; ++row) {
                    double factor = aug[row][col] / aug[col][col];
                    for (int j = col; j <= n; ++j)
                        aug[row][j] -= factor * aug[col][j];
                }
            }

            // Back substitution
            for (int i = n - 1; i >= 0; --i) {
                if (std::abs(aug[i][i]) < 1e-12) continue;
                dp[i] = aug[i][n];
                for (int j = i + 1; j < n; ++j)
                    dp[i] -= aug[i][j] * dp[j];
                dp[i] /= aug[i][i];
            }
        }

        // Apply step with line search
        double step = 1.0;
        for (int i = 0; i < n; ++i)
            state.params[i] += step * dp[i];
    }

    // Did not converge fully, but apply best solution
    apply_solver_state(state);
    return false;
}

int Sketch::degrees_of_freedom() const
{
    int dof = 0;
    for (const auto& e : m_entities) {
        switch (e.type) {
        case SketchEntityType::Point:  dof += 2; break;
        case SketchEntityType::Circle: dof += 1; break; // radius (center is a separate point)
        default: break;
        }
    }

    for (const auto& c : m_constraints) {
        switch (c.type) {
        case SketchConstraintType::Fixed:         dof -= 2; break;
        case SketchConstraintType::Coincident:    dof -= 2; break;
        case SketchConstraintType::Horizontal:    dof -= 1; break;
        case SketchConstraintType::Vertical:      dof -= 1; break;
        case SketchConstraintType::Distance:      dof -= 1; break;
        case SketchConstraintType::Parallel:      dof -= 1; break;
        case SketchConstraintType::Perpendicular: dof -= 1; break;
        case SketchConstraintType::Equal:         dof -= 1; break;
        case SketchConstraintType::Angle:         dof -= 1; break;
        case SketchConstraintType::Radius:        dof -= 1; break;
        case SketchConstraintType::Concentric:    dof -= 2; break;
        case SketchConstraintType::Midpoint:      dof -= 2; break;
        case SketchConstraintType::Tangent:       dof -= 1; break;
        case SketchConstraintType::Symmetric:     dof -= 2; break;
        }
    }

    return std::max(0, dof);
}

// ============================================================================
// Profile Extraction
// ============================================================================

std::vector<Sketch::Edge> Sketch::collect_profile_edges() const
{
    std::vector<Edge> edges;

    for (const auto& e : m_entities) {
        if (e.construction) continue;

        switch (e.type) {
        case SketchEntityType::Line: {
            const auto& line = e.as_line();
            edges.push_back({get_point_position(line.start_point_id),
                             get_point_position(line.end_point_id),
                             e.id});
            break;
        }
        case SketchEntityType::Circle: {
            // A circle is a closed profile by itself - tessellate it
            const auto& circle = e.as_circle();
            Vec2d center = get_point_position(circle.center_id);
            int n = std::max(16, (int)(2.0 * M_PI * circle.radius / 1.0)); // ~1mm per segment
            n = std::min(n, 360);
            for (int i = 0; i < n; ++i) {
                double a0 = 2.0 * M_PI * i / n;
                double a1 = 2.0 * M_PI * (i + 1) / n;
                Vec2d p0 = center + Vec2d(circle.radius * std::cos(a0), circle.radius * std::sin(a0));
                Vec2d p1 = center + Vec2d(circle.radius * std::cos(a1), circle.radius * std::sin(a1));
                edges.push_back({p0, p1, e.id});
            }
            break;
        }
        case SketchEntityType::Arc: {
            const auto& arc = e.as_arc();
            Vec2d center = get_point_position(arc.center_id);
            Vec2d start  = get_point_position(arc.start_id);
            Vec2d end    = get_point_position(arc.end_id);
            double r = (start - center).norm();
            double a_start = std::atan2(start.y() - center.y(), start.x() - center.x());
            double a_end   = std::atan2(end.y()   - center.y(), end.x()   - center.x());

            if (arc.clockwise) {
                if (a_end >= a_start) a_end -= 2.0 * M_PI;
            } else {
                if (a_end <= a_start) a_end += 2.0 * M_PI;
            }

            double span = std::abs(a_end - a_start);
            int n = std::max(8, (int)(span * r / 1.0));
            n = std::min(n, 180);

            for (int i = 0; i < n; ++i) {
                double t0 = (double)i / n;
                double t1 = (double)(i + 1) / n;
                double aa0 = a_start + t0 * (a_end - a_start);
                double aa1 = a_start + t1 * (a_end - a_start);
                Vec2d p0 = center + Vec2d(r * std::cos(aa0), r * std::sin(aa0));
                Vec2d p1 = center + Vec2d(r * std::cos(aa1), r * std::sin(aa1));
                edges.push_back({p0, p1, e.id});
            }
            break;
        }
        default: break;
        }
    }

    return edges;
}

std::vector<std::vector<Vec2d>> Sketch::chain_edges(const std::vector<Edge>& edges) const
{
    std::vector<std::vector<Vec2d>> profiles;
    if (edges.empty()) return profiles;

    const double snap_tol = 1e-4;

    // Build adjacency: for each edge endpoint, find connecting edges
    std::vector<bool> used(edges.size(), false);

    for (size_t start_idx = 0; start_idx < edges.size(); ++start_idx) {
        if (used[start_idx]) continue;

        std::vector<Vec2d> chain;
        chain.push_back(edges[start_idx].start);
        chain.push_back(edges[start_idx].end);
        used[start_idx] = true;

        bool found = true;
        while (found) {
            found = false;
            Vec2d tail = chain.back();

            for (size_t i = 0; i < edges.size(); ++i) {
                if (used[i]) continue;

                if ((edges[i].start - tail).norm() < snap_tol) {
                    chain.push_back(edges[i].end);
                    used[i] = true;
                    found   = true;
                    break;
                }
                if ((edges[i].end - tail).norm() < snap_tol) {
                    chain.push_back(edges[i].start);
                    used[i] = true;
                    found   = true;
                    break;
                }
            }
        }

        // Check if closed
        if (chain.size() >= 3 && (chain.front() - chain.back()).norm() < snap_tol) {
            chain.pop_back(); // Remove duplicate closing point
            profiles.push_back(std::move(chain));
        }
    }

    return profiles;
}

std::vector<std::vector<Vec2d>> Sketch::extract_closed_profiles() const
{
    auto edges = collect_profile_edges();
    return chain_edges(edges);
}

// ============================================================================
// Triangulation (ear-clipping for simple polygons)
// ============================================================================

std::vector<Vec3i32> Sketch::triangulate_polygon(const std::vector<Vec2d>& polygon)
{
    std::vector<Vec3i32> triangles;
    if (polygon.size() < 3) return triangles;

    // Simple ear-clipping triangulation
    std::vector<int> indices(polygon.size());
    std::iota(indices.begin(), indices.end(), 0);

    // Ensure CCW winding
    double area = 0.0;
    for (size_t i = 0; i < polygon.size(); ++i) {
        size_t j = (i + 1) % polygon.size();
        area += polygon[i].x() * polygon[j].y();
        area -= polygon[j].x() * polygon[i].y();
    }
    if (area < 0.0)
        std::reverse(indices.begin(), indices.end());

    auto is_convex = [&](int prev, int curr, int next) -> bool {
        Vec2d a = polygon[prev], b = polygon[curr], c = polygon[next];
        return (b.x() - a.x()) * (c.y() - a.y()) - (b.y() - a.y()) * (c.x() - a.x()) > 0;
    };

    auto point_in_triangle = [&](int pi, int ai, int bi, int ci) -> bool {
        Vec2d p = polygon[pi], a = polygon[ai], b = polygon[bi], c = polygon[ci];
        auto sign = [](Vec2d p1, Vec2d p2, Vec2d p3) {
            return (p1.x() - p3.x()) * (p2.y() - p3.y()) - (p2.x() - p3.x()) * (p1.y() - p3.y());
        };
        double d1 = sign(p, a, b);
        double d2 = sign(p, b, c);
        double d3 = sign(p, c, a);
        bool has_neg = (d1 < 0) || (d2 < 0) || (d3 < 0);
        bool has_pos = (d1 > 0) || (d2 > 0) || (d3 > 0);
        return !(has_neg && has_pos);
    };

    int safety = (int)polygon.size() * 3;
    while (indices.size() > 2 && safety-- > 0) {
        bool ear_found = false;
        size_t n = indices.size();

        for (size_t i = 0; i < n; ++i) {
            size_t prev = (i + n - 1) % n;
            size_t next = (i + 1) % n;

            if (!is_convex(indices[prev], indices[i], indices[next]))
                continue;

            bool contains_point = false;
            for (size_t j = 0; j < n; ++j) {
                if (j == prev || j == i || j == next) continue;
                if (point_in_triangle(indices[j], indices[prev], indices[i], indices[next])) {
                    contains_point = true;
                    break;
                }
            }

            if (!contains_point) {
                triangles.push_back(Vec3i32(indices[prev], indices[i], indices[next]));
                indices.erase(indices.begin() + i);
                ear_found = true;
                break;
            }
        }

        if (!ear_found) break;
    }

    return triangles;
}

// ============================================================================
// Mesh Generation - Extrude
// ============================================================================

indexed_triangle_set Sketch::extrude_polygon(const std::vector<Vec2d>& profile,
                                             const SketchPlane&       plane,
                                             double height, bool symmetric)
{
    indexed_triangle_set mesh;
    if (profile.size() < 3) return mesh;

    int n = (int)profile.size();
    double z_bottom = symmetric ? -height / 2.0 : 0.0;
    double z_top    = symmetric ?  height / 2.0 : height;

    // Generate vertices: bottom ring then top ring
    mesh.vertices.reserve(2 * n);
    for (int i = 0; i < n; ++i) {
        Vec3d p3d = plane.to_3d(profile[i]) + z_bottom * plane.normal;
        mesh.vertices.emplace_back(p3d.cast<float>());
    }
    for (int i = 0; i < n; ++i) {
        Vec3d p3d = plane.to_3d(profile[i]) + z_top * plane.normal;
        mesh.vertices.emplace_back(p3d.cast<float>());
    }

    // Side walls: quads between bottom and top rings
    mesh.indices.reserve(2 * n + 2 * (n - 2));
    for (int i = 0; i < n; ++i) {
        int i_next   = (i + 1) % n;
        int bottom_i = i;
        int bottom_n = i_next;
        int top_i    = n + i;
        int top_n    = n + i_next;
        mesh.indices.emplace_back(bottom_i, bottom_n, top_n);
        mesh.indices.emplace_back(bottom_i, top_n,    top_i);
    }

    // Cap triangulation
    auto cap_tris = triangulate_polygon(profile);

    // Bottom cap (reversed winding)
    for (const auto& tri : cap_tris)
        mesh.indices.emplace_back(tri(0), tri(2), tri(1));

    // Top cap
    for (const auto& tri : cap_tris)
        mesh.indices.emplace_back(n + tri(0), n + tri(1), n + tri(2));

    return mesh;
}

indexed_triangle_set Sketch::extrude(double height, bool symmetric) const
{
    auto profiles = extract_closed_profiles();
    if (profiles.empty()) return {};

    // Merge all profile extrusions
    indexed_triangle_set result;
    for (const auto& profile : profiles) {
        auto part = extrude_polygon(profile, m_plane, height, symmetric);
        // Merge into result
        int base_vertex = (int)result.vertices.size();
        result.vertices.insert(result.vertices.end(), part.vertices.begin(), part.vertices.end());
        for (const auto& face : part.indices)
            result.indices.emplace_back(face(0) + base_vertex, face(1) + base_vertex, face(2) + base_vertex);
    }

    return result;
}

// ============================================================================
// Mesh Generation - Revolve
// ============================================================================

indexed_triangle_set Sketch::revolve_polygon(const std::vector<Vec2d>& profile,
                                             const SketchPlane&       plane,
                                             const Vec2d& axis_origin,
                                             const Vec2d& axis_dir,
                                             double angle_rad, int segments)
{
    indexed_triangle_set mesh;
    if (profile.size() < 2) return mesh;

    int n = (int)profile.size();
    bool full_revolution = std::abs(angle_rad - 2.0 * M_PI) < 1e-6;

    // For each profile point, compute distance from the revolution axis
    // The axis is defined in 2D sketch-plane coordinates
    Vec2d axis_n = axis_dir.normalized();
    Vec2d axis_perp(-axis_n.y(), axis_n.x());

    // Generate vertices: for each angular step, rotate each profile point around the axis
    int num_steps = full_revolution ? segments : segments + 1;
    mesh.vertices.reserve(n * num_steps);

    for (int s = 0; s < num_steps; ++s) {
        double t     = (double)s / segments;
        double angle = t * angle_rad;
        double cos_a = std::cos(angle);
        double sin_a = std::sin(angle);

        for (int i = 0; i < n; ++i) {
            // Express profile point relative to axis
            Vec2d rel = profile[i] - axis_origin;
            double along = rel.dot(axis_n);  // distance along axis
            double perp  = rel.dot(axis_perp); // distance from axis

            // Rotate around axis: the "along" component stays, "perp" gets rotated
            // In 3D, the axis direction maps to sketch plane Y (or we rotate in the plane perpendicular to axis)
            // We need to construct 3D coordinates:
            Vec3d axis_3d_origin = plane.to_3d(axis_origin);
            Vec3d axis_3d_dir    = (plane.to_3d(axis_origin + axis_n) - axis_3d_origin).normalized();
            Vec3d radial_dir     = (plane.to_3d(axis_origin + axis_perp) - axis_3d_origin).normalized();
            Vec3d tangent_dir    = axis_3d_dir.cross(radial_dir).normalized();

            Vec3d pt3d = axis_3d_origin + along * axis_3d_dir
                       + perp * cos_a * radial_dir
                       + perp * sin_a * tangent_dir;

            mesh.vertices.emplace_back(pt3d.cast<float>());
        }
    }

    // Generate faces: quads between adjacent rings
    mesh.indices.reserve(2 * n * segments);
    for (int s = 0; s < segments; ++s) {
        int ring_curr = s * n;
        int ring_next = full_revolution ? ((s + 1) % segments) * n : (s + 1) * n;

        for (int i = 0; i < n; ++i) {
            int i_next = (i + 1) % n;
            int v00 = ring_curr + i;
            int v01 = ring_curr + i_next;
            int v10 = ring_next + i;
            int v11 = ring_next + i_next;

            mesh.indices.emplace_back(v00, v01, v11);
            mesh.indices.emplace_back(v00, v11, v10);
        }
    }

    // Cap the ends if not a full revolution
    if (!full_revolution) {
        auto cap_tris = triangulate_polygon(profile);

        // Start cap (reversed winding)
        for (const auto& tri : cap_tris)
            mesh.indices.emplace_back(tri(0), tri(2), tri(1));

        // End cap
        int last_ring = (num_steps - 1) * n;
        for (const auto& tri : cap_tris)
            mesh.indices.emplace_back(last_ring + tri(0), last_ring + tri(1), last_ring + tri(2));
    }

    return mesh;
}

indexed_triangle_set Sketch::revolve(const Vec2d& axis_origin, const Vec2d& axis_dir,
                                     double angle_deg, int segments) const
{
    auto profiles = extract_closed_profiles();
    if (profiles.empty()) return {};

    double angle_rad = angle_deg * M_PI / 180.0;

    indexed_triangle_set result;
    for (const auto& profile : profiles) {
        auto part = revolve_polygon(profile, m_plane, axis_origin, axis_dir, angle_rad, segments);
        int base_vertex = (int)result.vertices.size();
        result.vertices.insert(result.vertices.end(), part.vertices.begin(), part.vertices.end());
        for (const auto& face : part.indices)
            result.indices.emplace_back(face(0) + base_vertex, face(1) + base_vertex, face(2) + base_vertex);
    }

    return result;
}

} // namespace Slic3r
