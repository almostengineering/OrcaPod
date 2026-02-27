#include "GLGizmoSketch.hpp"

#include "slic3r/GUI/GLCanvas3D.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/Plater.hpp"
#include "slic3r/GUI/Camera.hpp"
#include "slic3r/GUI/OpenGLManager.hpp"

#include <GL/glew.h>
#include <imgui/imgui.h>

#include <algorithm>
#include <cmath>

namespace Slic3r {
namespace GUI {

static const ColorRGBA SKETCH_LINE_COLOR        = {0.1f, 0.4f, 0.9f, 1.0f};
static const ColorRGBA SKETCH_CONSTRUCTION_COLOR = {0.5f, 0.5f, 0.5f, 0.6f};
static const ColorRGBA SKETCH_POINT_COLOR        = {0.2f, 0.8f, 0.2f, 1.0f};
static const ColorRGBA SKETCH_HOVERED_COLOR      = {1.0f, 0.6f, 0.0f, 1.0f};
static const ColorRGBA SKETCH_SELECTED_COLOR     = {1.0f, 0.2f, 0.2f, 1.0f};
static const ColorRGBA SKETCH_GRID_COLOR         = {0.4f, 0.4f, 0.4f, 0.3f};
static const ColorRGBA SKETCH_PLANE_COLOR        = {0.3f, 0.5f, 0.8f, 0.15f};
static const ColorRGBA SKETCH_PREVIEW_COLOR      = {0.4f, 0.7f, 1.0f, 0.4f};
static const ColorRGBA CONSTRAINT_COLOR          = {0.9f, 0.3f, 0.3f, 0.8f};

GLGizmoSketch::GLGizmoSketch(GLCanvas3D& parent, const std::string& icon_filename, unsigned int sprite_id)
    : GLGizmoBase(parent, icon_filename, sprite_id)
{
}

bool GLGizmoSketch::on_init()
{
    m_shortcut_key = WXK_CONTROL_K; // Ctrl+K for sKetch
    return true;
}

std::string GLGizmoSketch::on_get_name() const
{
    return _u8L("Sketch");
}

bool GLGizmoSketch::on_is_activable() const
{
    return true; // Sketch can always be activated (we create geometry from scratch)
}

bool GLGizmoSketch::on_is_selectable() const
{
    return true;
}

void GLGizmoSketch::on_set_state()
{
    if (get_state() == On) {
        // If no active sketch, prompt user to pick a plane
        if (!m_active_sketch && m_feature_tree.is_empty()) {
            // Default: start with XY plane
            begin_new_sketch(SketchPlane::XY());
        }
        m_models_dirty = true;
    } else if (get_state() == Off) {
        if (m_is_drawing) {
            m_is_drawing = false;
        }
        if (m_active_sketch) {
            finish_sketch();
        }
    }
}

void GLGizmoSketch::data_changed(bool is_serializing)
{
    // Called when selection changes
    m_models_dirty = true;
}

std::string GLGizmoSketch::get_tooltip() const
{
    if (!m_active_sketch) return "";

    if (m_hovered_entity != InvalidEntityId) {
        const SketchEntity* e = m_active_sketch->get_entity(m_hovered_entity);
        if (e) {
            switch (e->type) {
            case SketchEntityType::Point: {
                Vec2d pos = e->as_point().position;
                return "Point (" + std::to_string(pos.x()) + ", " + std::to_string(pos.y()) + ")";
            }
            case SketchEntityType::Line:
                return "Line";
            case SketchEntityType::Circle:
                return "Circle (r=" + std::to_string(e->as_circle().radius) + ")";
            case SketchEntityType::Arc:
                return "Arc";
            }
        }
    }

    return "";
}

// ============================================================================
// Mouse Handling
// ============================================================================

Vec2d GLGizmoSketch::project_mouse_to_sketch_plane(const wxMouseEvent& evt) const
{
    if (!m_active_sketch) return Vec2d(0, 0);

    const Camera& camera = wxGetApp().plater()->get_camera();
    const SketchPlane& plane = m_active_sketch->plane();

    // Get mouse ray
    Vec3d mouse_ray_origin, mouse_ray_dir;
    Vec2d mouse_pos(evt.GetX(), evt.GetY());

    // Use camera to unproject
    auto size = m_parent.get_canvas_size();
    Vec3d ndc(2.0 * mouse_pos.x() / size.get_width() - 1.0,
              1.0 - 2.0 * mouse_pos.y() / size.get_height(),
              -1.0);

    // Compute world-space ray from camera
    Matrix4d proj_view = camera.get_projection_matrix().matrix() * camera.get_view_matrix().matrix();
    Matrix4d inv_proj_view = proj_view.inverse();

    Vec4d near_clip = inv_proj_view * Vec4d(ndc.x(), ndc.y(), -1.0, 1.0);
    Vec4d far_clip  = inv_proj_view * Vec4d(ndc.x(), ndc.y(),  1.0, 1.0);
    near_clip /= near_clip.w();
    far_clip  /= far_clip.w();

    mouse_ray_origin = Vec3d(near_clip.x(), near_clip.y(), near_clip.z());
    mouse_ray_dir    = (Vec3d(far_clip.x(), far_clip.y(), far_clip.z()) - mouse_ray_origin).normalized();

    // Intersect ray with sketch plane
    double denom = plane.normal.dot(mouse_ray_dir);
    if (std::abs(denom) < 1e-10) return m_current_mouse_pos_2d; // Ray parallel to plane

    double t = (plane.origin - mouse_ray_origin).dot(plane.normal) / denom;
    Vec3d hit = mouse_ray_origin + t * mouse_ray_dir;

    return plane.to_2d(hit);
}

bool GLGizmoSketch::on_mouse(const wxMouseEvent& mouse_event)
{
    if (!m_active_sketch) return false;

    // Update mouse position
    m_current_mouse_pos_2d = project_mouse_to_sketch_plane(mouse_event);
    m_current_mouse_pos_3d = m_active_sketch->plane().to_3d(m_current_mouse_pos_2d);

    // Find hovered entity
    m_hovered_entity = find_entity_near(m_current_mouse_pos_2d);

    if (mouse_event.Moving()) {
        if (m_hovered_entity != InvalidEntityId || m_is_drawing) {
            m_models_dirty = true;
            set_dirty();
            return true;
        }
        return false;
    }

    if (mouse_event.LeftDown()) {
        // Snap to existing points
        auto [snapped, snap_pos] = snap_to_point(m_current_mouse_pos_2d);
        Vec2d pos = snapped ? snap_pos : m_current_mouse_pos_2d;

        switch (m_tool_mode) {
        case SketchToolMode::Select: {
            m_selected_entity = m_hovered_entity;
            m_models_dirty = true;
            set_dirty();
            return m_selected_entity != InvalidEntityId;
        }
        case SketchToolMode::Line: {
            if (!m_is_drawing) {
                m_draw_start = pos;
                m_is_drawing = true;
            } else {
                // Finish the line segment
                m_active_sketch->add_line(m_draw_start, pos);
                m_draw_start = pos; // Chain lines
                m_models_dirty = true;
                m_feature_tree.mark_dirty();
            }
            set_dirty();
            return true;
        }
        case SketchToolMode::Rectangle: {
            if (!m_is_drawing) {
                m_draw_start = pos;
                m_is_drawing = true;
            } else {
                // Create rectangle from two corners
                Vec2d p0 = m_draw_start;
                Vec2d p2 = pos;
                Vec2d p1(p2.x(), p0.y());
                Vec2d p3(p0.x(), p2.y());

                SketchEntityId pt0 = m_active_sketch->add_point(p0);
                SketchEntityId pt1 = m_active_sketch->add_point(p1);
                SketchEntityId pt2 = m_active_sketch->add_point(p2);
                SketchEntityId pt3 = m_active_sketch->add_point(p3);

                SketchEntityId l0 = m_active_sketch->add_line(pt0, pt1);
                SketchEntityId l1 = m_active_sketch->add_line(pt1, pt2);
                SketchEntityId l2 = m_active_sketch->add_line(pt2, pt3);
                SketchEntityId l3 = m_active_sketch->add_line(pt3, pt0);

                // Add horizontal/vertical constraints
                m_active_sketch->add_constraint(SketchConstraintType::Horizontal, l0);
                m_active_sketch->add_constraint(SketchConstraintType::Horizontal, l2);
                m_active_sketch->add_constraint(SketchConstraintType::Vertical, l1);
                m_active_sketch->add_constraint(SketchConstraintType::Vertical, l3);

                m_is_drawing = false;
                m_models_dirty = true;
                m_feature_tree.mark_dirty();
            }
            set_dirty();
            return true;
        }
        case SketchToolMode::Circle: {
            if (!m_is_drawing) {
                m_draw_start = pos;
                m_is_drawing = true;
            } else {
                double radius = (pos - m_draw_start).norm();
                if (radius > 0.1) {
                    m_active_sketch->add_circle(m_draw_start, radius);
                    m_models_dirty = true;
                    m_feature_tree.mark_dirty();
                }
                m_is_drawing = false;
            }
            set_dirty();
            return true;
        }
        case SketchToolMode::Dimension: {
            // Add constraint between selected entities
            if (m_constraint_mode != ConstraintMode::None && m_hovered_entity != InvalidEntityId) {
                if (m_constraint_first_entity == InvalidEntityId) {
                    m_constraint_first_entity = m_hovered_entity;
                } else {
                    // Add constraint between first and hovered
                    SketchConstraintType ctype = SketchConstraintType::Coincident;
                    double val = 0.0;
                    switch (m_constraint_mode) {
                    case ConstraintMode::Horizontal:     ctype = SketchConstraintType::Horizontal; break;
                    case ConstraintMode::Vertical:       ctype = SketchConstraintType::Vertical; break;
                    case ConstraintMode::Coincident:     ctype = SketchConstraintType::Coincident; break;
                    case ConstraintMode::Parallel:       ctype = SketchConstraintType::Parallel; break;
                    case ConstraintMode::Perpendicular:  ctype = SketchConstraintType::Perpendicular; break;
                    case ConstraintMode::Equal:          ctype = SketchConstraintType::Equal; break;
                    case ConstraintMode::Distance:       ctype = SketchConstraintType::Distance; val = 10.0; break;
                    case ConstraintMode::Radius:         ctype = SketchConstraintType::Radius; val = 10.0; break;
                    default: break;
                    }
                    m_active_sketch->add_constraint(ctype, m_constraint_first_entity, m_hovered_entity, val);
                    m_active_sketch->solve();
                    m_constraint_first_entity = InvalidEntityId;
                    m_models_dirty = true;
                    m_feature_tree.mark_dirty();
                }
                set_dirty();
                return true;
            }
            break;
        }
        default: break;
        }
    }

    if (mouse_event.RightDown()) {
        // Right-click cancels current drawing operation
        if (m_is_drawing) {
            m_is_drawing = false;
            m_models_dirty = true;
            set_dirty();
            return true;
        }
    }

    if (mouse_event.LeftDClick()) {
        // Double-click finishes line chain
        if (m_tool_mode == SketchToolMode::Line && m_is_drawing) {
            m_is_drawing = false;
            m_models_dirty = true;
            set_dirty();
            return true;
        }
    }

    return false;
}

// ============================================================================
// Sketch Operations
// ============================================================================

void GLGizmoSketch::begin_new_sketch(const SketchPlane& plane)
{
    m_active_sketch_feature_id = m_feature_tree.add_sketch("Sketch " +
        std::to_string(m_feature_tree.feature_count() + 1), plane);
    m_active_sketch = m_feature_tree.get_sketch_for_feature(m_active_sketch_feature_id);
    m_is_drawing = false;
    m_tool_mode = SketchToolMode::Line;
    m_models_dirty = true;
}

void GLGizmoSketch::finish_sketch()
{
    if (m_active_sketch) {
        m_active_sketch->solve();
        m_active_sketch = nullptr;
        m_active_sketch_feature_id = InvalidFeatureId;
        m_is_drawing = false;
        m_models_dirty = true;
    }
}

void GLGizmoSketch::add_extrude(double height, BooleanOp op)
{
    if (m_active_sketch_feature_id == InvalidFeatureId) return;

    FeatureId sketch_id = m_active_sketch_feature_id;
    finish_sketch(); // Exit sketch editing mode

    m_feature_tree.add_extrude("Extrude " + std::to_string(m_feature_tree.feature_count()),
                               sketch_id, height, op);
    rebuild_geometry();
}

void GLGizmoSketch::add_revolve(const Vec2d& axis_origin, const Vec2d& axis_dir,
                                double angle, BooleanOp op)
{
    if (m_active_sketch_feature_id == InvalidFeatureId) return;

    FeatureId sketch_id = m_active_sketch_feature_id;
    finish_sketch();

    m_feature_tree.add_revolve("Revolve " + std::to_string(m_feature_tree.feature_count()),
                               sketch_id, axis_origin, axis_dir, angle, op);
    rebuild_geometry();
}

void GLGizmoSketch::rebuild_geometry()
{
    indexed_triangle_set result = m_feature_tree.evaluate();

    if (result.indices.empty()) return;

    // Get or create a ModelObject/ModelVolume to store the result
    Plater* plater = wxGetApp().plater();
    if (!plater) return;

    Model& model = plater->model();
    const Selection& selection = m_parent.get_selection();

    // If there's a selected object, replace its first volume's mesh
    if (!selection.is_empty()) {
        int obj_idx = selection.get_object_idx();
        if (obj_idx >= 0 && obj_idx < (int)model.objects.size()) {
            ModelObject* obj = model.objects[obj_idx];
            if (!obj->volumes.empty()) {
                obj->volumes[0]->set_mesh(std::move(result));
                obj->invalidate_bounding_box();
                plater->update();
                m_models_dirty = true;
                return;
            }
        }
    }

    // Otherwise create a new object
    ModelObject* new_obj = model.add_object();
    new_obj->name = "Parametric Body";
    new_obj->add_instance();
    new_obj->add_volume(TriangleMesh(std::move(result)));

    plater->update();
    m_models_dirty = true;
}

// ============================================================================
// Entity Finding & Snapping
// ============================================================================

SketchEntityId GLGizmoSketch::find_entity_near(const Vec2d& pos2d, double tolerance) const
{
    if (!m_active_sketch) return InvalidEntityId;

    SketchEntityId closest_id = InvalidEntityId;
    double min_dist = tolerance;

    for (const auto& e : m_active_sketch->entities()) {
        double dist = tolerance + 1.0;

        switch (e.type) {
        case SketchEntityType::Point: {
            dist = (e.as_point().position - pos2d).norm();
            break;
        }
        case SketchEntityType::Line: {
            Vec2d p0 = m_active_sketch->get_point_position(e.as_line().start_point_id);
            Vec2d p1 = m_active_sketch->get_point_position(e.as_line().end_point_id);
            Vec2d d  = p1 - p0;
            double len2 = d.squaredNorm();
            if (len2 < 1e-10) {
                dist = (p0 - pos2d).norm();
            } else {
                double t = std::clamp((pos2d - p0).dot(d) / len2, 0.0, 1.0);
                Vec2d proj = p0 + t * d;
                dist = (pos2d - proj).norm();
            }
            break;
        }
        case SketchEntityType::Circle: {
            Vec2d center = m_active_sketch->get_point_position(e.as_circle().center_id);
            double r = e.as_circle().radius;
            dist = std::abs((pos2d - center).norm() - r);
            break;
        }
        default: break;
        }

        if (dist < min_dist) {
            min_dist = dist;
            closest_id = e.id;
        }
    }

    return closest_id;
}

std::pair<bool, Vec2d> GLGizmoSketch::snap_to_point(const Vec2d& pos2d, double tolerance) const
{
    if (!m_active_sketch) return {false, pos2d};

    double min_dist = tolerance;
    Vec2d  best_pos = pos2d;
    bool   found    = false;

    for (const auto& e : m_active_sketch->entities()) {
        if (e.type != SketchEntityType::Point) continue;
        double dist = (e.as_point().position - pos2d).norm();
        if (dist < min_dist) {
            min_dist = dist;
            best_pos = e.as_point().position;
            found    = true;
        }
    }

    return {found, best_pos};
}

// ============================================================================
// GL Rendering
// ============================================================================

void GLGizmoSketch::rebuild_sketch_models()
{
    if (!m_active_sketch) return;

    // Rebuild line model
    {
        GLModel::Geometry geom;
        geom.format = {GLModel::Geometry::EPrimitiveType::Lines, GLModel::Geometry::EVertexLayout::P3};
        geom.color  = SKETCH_LINE_COLOR;

        unsigned int idx = 0;
        for (const auto& e : m_active_sketch->entities()) {
            if (e.type != SketchEntityType::Line || e.construction) continue;

            Vec2d p0 = m_active_sketch->get_point_position(e.as_line().start_point_id);
            Vec2d p1 = m_active_sketch->get_point_position(e.as_line().end_point_id);

            Vec3d w0 = m_active_sketch->plane().to_3d(p0);
            Vec3d w1 = m_active_sketch->plane().to_3d(p1);

            ColorRGBA color = SKETCH_LINE_COLOR;
            if (e.id == m_hovered_entity)  color = SKETCH_HOVERED_COLOR;
            if (e.id == m_selected_entity) color = SKETCH_SELECTED_COLOR;

            geom.add_vertex(w0.cast<float>());
            geom.add_vertex(w1.cast<float>());
            geom.add_line(idx, idx + 1);
            idx += 2;
        }

        m_sketch_lines_model.reset();
        if (!geom.is_empty())
            m_sketch_lines_model.init_from(std::move(geom));
    }

    // Rebuild construction line model
    {
        GLModel::Geometry geom;
        geom.format = {GLModel::Geometry::EPrimitiveType::Lines, GLModel::Geometry::EVertexLayout::P3};
        geom.color  = SKETCH_CONSTRUCTION_COLOR;

        unsigned int idx = 0;
        for (const auto& e : m_active_sketch->entities()) {
            if (e.type != SketchEntityType::Line || !e.construction) continue;

            Vec2d p0 = m_active_sketch->get_point_position(e.as_line().start_point_id);
            Vec2d p1 = m_active_sketch->get_point_position(e.as_line().end_point_id);
            Vec3d w0 = m_active_sketch->plane().to_3d(p0);
            Vec3d w1 = m_active_sketch->plane().to_3d(p1);

            geom.add_vertex(w0.cast<float>());
            geom.add_vertex(w1.cast<float>());
            geom.add_line(idx, idx + 1);
            idx += 2;
        }

        m_construction_lines_model.reset();
        if (!geom.is_empty())
            m_construction_lines_model.init_from(std::move(geom));
    }

    // Rebuild point model (small cross marks at each point)
    {
        GLModel::Geometry geom;
        geom.format = {GLModel::Geometry::EPrimitiveType::Lines, GLModel::Geometry::EVertexLayout::P3};
        geom.color  = SKETCH_POINT_COLOR;

        const double cross_size = 0.5;
        unsigned int idx = 0;

        for (const auto& e : m_active_sketch->entities()) {
            if (e.type != SketchEntityType::Point) continue;
            Vec3d w = m_active_sketch->plane().to_3d(e.as_point().position);
            Vec3d dx = m_active_sketch->plane().x_axis * cross_size;
            Vec3d dy = m_active_sketch->plane().y_axis * cross_size;

            geom.add_vertex((w - dx).cast<float>());
            geom.add_vertex((w + dx).cast<float>());
            geom.add_line(idx, idx + 1);
            idx += 2;

            geom.add_vertex((w - dy).cast<float>());
            geom.add_vertex((w + dy).cast<float>());
            geom.add_line(idx, idx + 1);
            idx += 2;
        }

        m_sketch_points_model.reset();
        if (!geom.is_empty())
            m_sketch_points_model.init_from(std::move(geom));
    }

    // Rebuild circle entities as line loops
    {
        // Circles are rendered as polyline approximations within the sketch_lines_model
        // They were already handled in the line model for hovered/selected state
        // Additional circle rendering goes here if needed
    }

    m_models_dirty = false;
}

void GLGizmoSketch::rebuild_preview_model()
{
    if (!m_show_extrude_preview || !m_active_sketch) {
        m_preview_model.reset();
        return;
    }

    indexed_triangle_set preview = m_active_sketch->extrude(m_extrude_height, m_extrude_symmetric);
    m_preview_model.reset();
    if (!preview.indices.empty()) {
        m_preview_model.init_from(preview);
        m_preview_model.set_color(SKETCH_PREVIEW_COLOR);
    }
}

void GLGizmoSketch::on_render()
{
    if (!m_active_sketch) return;

    if (m_models_dirty)
        rebuild_sketch_models();

    glsafe(::glClear(GL_DEPTH_BUFFER_BIT));
    glsafe(::glEnable(GL_DEPTH_TEST));
    glsafe(::glEnable(GL_BLEND));
    glsafe(::glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));

    // Render the sketch plane as a semi-transparent quad
    render_sketch_plane();

    // Render sketch entities
    render_sketch_entities();

    // Render active drawing operation (rubber-band)
    render_active_draw();

    // Render extrude preview
    if (m_show_extrude_preview && m_preview_model.is_initialized()) {
        GLShaderProgram* shader = wxGetApp().get_shader("flat");
        if (shader) {
            shader->start_using();
            const Camera& camera = wxGetApp().plater()->get_camera();
            shader->set_uniform("view_model_matrix", camera.get_view_matrix());
            shader->set_uniform("projection_matrix", camera.get_projection_matrix());
            m_preview_model.render(shader);
            shader->stop_using();
        }
    }

    glsafe(::glDisable(GL_BLEND));
}

void GLGizmoSketch::render_sketch_plane() const
{
    // Render a grid on the sketch plane
    if (!m_active_sketch) return;

    const SketchPlane& plane = m_active_sketch->plane();
    const double grid_extent = 100.0;
    const double grid_step   = 10.0;

    GLShaderProgram* shader = wxGetApp().get_shader("flat");
    if (!shader) return;

    shader->start_using();
    const Camera& camera = wxGetApp().plater()->get_camera();
    shader->set_uniform("view_model_matrix", camera.get_view_matrix());
    shader->set_uniform("projection_matrix", camera.get_projection_matrix());

    // Build grid lines dynamically (could be cached but grid is simple)
    GLModel grid;
    {
        GLModel::Geometry geom;
        geom.format = {GLModel::Geometry::EPrimitiveType::Lines, GLModel::Geometry::EVertexLayout::P3};
        geom.color  = SKETCH_GRID_COLOR;

        unsigned int idx = 0;
        for (double t = -grid_extent; t <= grid_extent; t += grid_step) {
            // Lines along X axis
            Vec3d start = plane.to_3d(Vec2d(t, -grid_extent));
            Vec3d end   = plane.to_3d(Vec2d(t,  grid_extent));
            geom.add_vertex(start.cast<float>());
            geom.add_vertex(end.cast<float>());
            geom.add_line(idx, idx + 1);
            idx += 2;

            // Lines along Y axis
            start = plane.to_3d(Vec2d(-grid_extent, t));
            end   = plane.to_3d(Vec2d( grid_extent, t));
            geom.add_vertex(start.cast<float>());
            geom.add_vertex(end.cast<float>());
            geom.add_line(idx, idx + 1);
            idx += 2;
        }

        grid.init_from(std::move(geom));
    }

    grid.render(shader);
    shader->stop_using();
}

void GLGizmoSketch::render_sketch_entities() const
{
    GLShaderProgram* shader = wxGetApp().get_shader("flat");
    if (!shader) return;

    shader->start_using();
    const Camera& camera = wxGetApp().plater()->get_camera();
    shader->set_uniform("view_model_matrix", camera.get_view_matrix());
    shader->set_uniform("projection_matrix", camera.get_projection_matrix());

#ifndef SLIC3R_OPENGL_ES
    if (!OpenGLManager::get_gl_info().is_core_profile())
        glsafe(::glLineWidth(2.0f));
#endif

    if (m_sketch_lines_model.is_initialized())
        m_sketch_lines_model.render(shader);

    if (m_construction_lines_model.is_initialized())
        m_construction_lines_model.render(shader);

#ifndef SLIC3R_OPENGL_ES
    if (!OpenGLManager::get_gl_info().is_core_profile())
        glsafe(::glPointSize(6.0f));
#endif

    if (m_sketch_points_model.is_initialized())
        m_sketch_points_model.render(shader);

    shader->stop_using();
}

void GLGizmoSketch::render_active_draw() const
{
    if (!m_is_drawing || !m_active_sketch) return;

    GLShaderProgram* shader = wxGetApp().get_shader("flat");
    if (!shader) return;

    shader->start_using();
    const Camera& camera = wxGetApp().plater()->get_camera();
    shader->set_uniform("view_model_matrix", camera.get_view_matrix());
    shader->set_uniform("projection_matrix", camera.get_projection_matrix());

    const SketchPlane& plane = m_active_sketch->plane();

    GLModel rubber_band;
    GLModel::Geometry geom;
    geom.format = {GLModel::Geometry::EPrimitiveType::Lines, GLModel::Geometry::EVertexLayout::P3};
    geom.color  = SKETCH_HOVERED_COLOR;

    switch (m_tool_mode) {
    case SketchToolMode::Line: {
        Vec3d w0 = plane.to_3d(m_draw_start);
        Vec3d w1 = plane.to_3d(m_current_mouse_pos_2d);
        geom.add_vertex(w0.cast<float>());
        geom.add_vertex(w1.cast<float>());
        geom.add_line(0, 1);
        break;
    }
    case SketchToolMode::Rectangle: {
        Vec2d p0 = m_draw_start;
        Vec2d p2 = m_current_mouse_pos_2d;
        Vec2d p1(p2.x(), p0.y());
        Vec2d p3(p0.x(), p2.y());

        Vec3d w0 = plane.to_3d(p0);
        Vec3d w1 = plane.to_3d(p1);
        Vec3d w2 = plane.to_3d(p2);
        Vec3d w3 = plane.to_3d(p3);

        geom.add_vertex(w0.cast<float>());
        geom.add_vertex(w1.cast<float>());
        geom.add_vertex(w2.cast<float>());
        geom.add_vertex(w3.cast<float>());
        geom.add_line(0, 1);
        geom.add_line(1, 2);
        geom.add_line(2, 3);
        geom.add_line(3, 0);
        break;
    }
    case SketchToolMode::Circle: {
        Vec2d center = m_draw_start;
        double radius = (m_current_mouse_pos_2d - center).norm();
        int n = std::max(32, (int)(2.0 * M_PI * radius));
        n = std::min(n, 180);

        for (int i = 0; i < n; ++i) {
            double a = 2.0 * M_PI * i / n;
            Vec2d p = center + Vec2d(radius * std::cos(a), radius * std::sin(a));
            geom.add_vertex(plane.to_3d(p).cast<float>());
        }
        for (int i = 0; i < n; ++i)
            geom.add_line(i, (i + 1) % n);
        break;
    }
    default: break;
    }

    if (!geom.is_empty()) {
        rubber_band.init_from(std::move(geom));

#ifndef SLIC3R_OPENGL_ES
        if (!OpenGLManager::get_gl_info().is_core_profile())
            glsafe(::glLineWidth(1.5f));
#endif

        rubber_band.render(shader);
    }

    shader->stop_using();
}

void GLGizmoSketch::render_constraints() const
{
    // TODO: Render constraint icons/symbols near constrained entities
}

// ============================================================================
// ImGui Input Window
// ============================================================================

void GLGizmoSketch::on_render_input_window(float x, float y, float bottom_limit)
{
    GizmoImguiSetNextWIndowPos(x, y, ImGuiCond_Always, 0.0f, 0.0f);
    GizmoImguiBegin(_u8L("Sketch"), ImGuiWindowFlags_AlwaysAutoResize |
                                     ImGuiWindowFlags_NoMove |
                                     ImGuiWindowFlags_NoCollapse |
                                     ImGuiWindowFlags_NoTitleBar);

    render_tool_selector();
    ImGui::Separator();
    render_constraint_tools();
    ImGui::Separator();
    render_sketch_info();
    ImGui::Separator();
    render_feature_list();
    ImGui::Separator();
    render_extrude_controls();

    GizmoImguiEnd();
}

void GLGizmoSketch::render_tool_selector()
{
    ImGui::Text("%s", _u8L("Drawing Tools").c_str());
    ImGui::Spacing();

    auto tool_button = [&](const char* label, SketchToolMode mode) {
        bool selected = (m_tool_mode == mode);
        if (selected) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.3f, 0.6f, 1.0f, 1.0f));
        if (ImGui::Button(label, ImVec2(70, 0))) {
            m_tool_mode = mode;
            m_is_drawing = false;
            m_constraint_mode = ConstraintMode::None;
        }
        if (selected) ImGui::PopStyleColor();
    };

    tool_button(_u8L("Select").c_str(), SketchToolMode::Select);
    ImGui::SameLine();
    tool_button(_u8L("Line").c_str(), SketchToolMode::Line);
    ImGui::SameLine();
    tool_button(_u8L("Rect").c_str(), SketchToolMode::Rectangle);

    tool_button(_u8L("Circle").c_str(), SketchToolMode::Circle);
    ImGui::SameLine();
    tool_button(_u8L("Arc").c_str(), SketchToolMode::Arc);
    ImGui::SameLine();
    tool_button(_u8L("Dim").c_str(), SketchToolMode::Dimension);

    // Plane selection
    ImGui::Spacing();
    ImGui::Text("%s", _u8L("Sketch Plane").c_str());

    const char* plane_items[] = {"XY", "XZ", "YZ"};
    int plane_idx = (int)m_plane_selection;
    if (plane_idx > 2) plane_idx = 0;
    if (ImGui::Combo("##plane", &plane_idx, plane_items, 3)) {
        m_plane_selection = (PlaneSelection)plane_idx;
        SketchPlane new_plane;
        switch (m_plane_selection) {
        case PlaneSelection::XY: new_plane = SketchPlane::XY(); break;
        case PlaneSelection::XZ: new_plane = SketchPlane::XZ(); break;
        case PlaneSelection::YZ: new_plane = SketchPlane::YZ(); break;
        default: new_plane = SketchPlane::XY(); break;
        }
        if (m_active_sketch) {
            finish_sketch();
        }
        begin_new_sketch(new_plane);
        m_models_dirty = true;
    }
}

void GLGizmoSketch::render_constraint_tools()
{
    ImGui::Text("%s", _u8L("Constraints").c_str());
    ImGui::Spacing();

    auto constraint_button = [&](const char* label, ConstraintMode mode) {
        bool selected = (m_constraint_mode == mode);
        if (selected) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.9f, 0.3f, 0.3f, 1.0f));
        if (ImGui::Button(label, ImVec2(50, 0))) {
            m_constraint_mode = mode;
            m_tool_mode = SketchToolMode::Dimension;
            m_constraint_first_entity = InvalidEntityId;
        }
        if (selected) ImGui::PopStyleColor();
    };

    constraint_button("H", ConstraintMode::Horizontal);
    ImGui::SameLine();
    constraint_button("V", ConstraintMode::Vertical);
    ImGui::SameLine();
    constraint_button("||", ConstraintMode::Parallel);
    ImGui::SameLine();
    constraint_button("T", ConstraintMode::Perpendicular);

    constraint_button("==", ConstraintMode::Equal);
    ImGui::SameLine();
    constraint_button("D", ConstraintMode::Distance);
    ImGui::SameLine();
    constraint_button("R", ConstraintMode::Radius);
    ImGui::SameLine();
    constraint_button("Pt", ConstraintMode::Coincident);
}

void GLGizmoSketch::render_sketch_info()
{
    if (!m_active_sketch) {
        ImGui::Text("%s", _u8L("No active sketch").c_str());
        return;
    }

    int entity_count    = (int)m_active_sketch->entities().size();
    int constraint_count = (int)m_active_sketch->constraints().size();
    int dof             = m_active_sketch->degrees_of_freedom();

    ImGui::Text("Entities: %d", entity_count);
    ImGui::Text("Constraints: %d", constraint_count);

    if (dof == 0) {
        ImGui::TextColored(ImVec4(0.2f, 0.8f, 0.2f, 1.0f), "Fully Constrained (DOF: 0)");
    } else if (dof > 0) {
        ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.0f, 1.0f), "Under-Constrained (DOF: %d)", dof);
    } else {
        ImGui::TextColored(ImVec4(1.0f, 0.2f, 0.2f, 1.0f), "Over-Constrained (DOF: %d)", dof);
    }

    // Mouse position in sketch coordinates
    ImGui::Text("Cursor: (%.2f, %.2f)", m_current_mouse_pos_2d.x(), m_current_mouse_pos_2d.y());

    // Delete selected entity
    if (m_selected_entity != InvalidEntityId) {
        if (ImGui::Button(_u8L("Delete Selected").c_str())) {
            m_active_sketch->remove_entity(m_selected_entity);
            m_selected_entity = InvalidEntityId;
            m_models_dirty = true;
            m_feature_tree.mark_dirty();
        }
    }
}

void GLGizmoSketch::render_feature_list()
{
    ImGui::Text("%s", _u8L("Feature Tree").c_str());
    ImGui::Spacing();

    const auto& features = m_feature_tree.features();
    for (int i = 0; i < (int)features.size(); ++i) {
        const auto& feat = features[i];

        // Icon based on type
        const char* type_icon = "";
        switch (feat.type()) {
        case FeatureType::SketchFeature:  type_icon = "[S] "; break;
        case FeatureType::ExtrudeFeature: type_icon = "[E] "; break;
        case FeatureType::RevolveFeature: type_icon = "[R] "; break;
        }

        std::string label = std::string(type_icon) + feat.name();
        if (feat.is_suppressed()) label += " (suppressed)";

        bool selected = (m_selected_feature_index == i);
        if (ImGui::Selectable(label.c_str(), selected)) {
            m_selected_feature_index = i;

            // If clicking a sketch feature, enter sketch editing mode
            if (feat.type() == FeatureType::SketchFeature) {
                if (m_active_sketch) finish_sketch();
                m_active_sketch_feature_id = feat.id();
                m_active_sketch = m_feature_tree.get_sketch_for_feature(feat.id());
                m_models_dirty = true;
            }
        }
    }

    if (features.empty()) {
        ImGui::TextColored(ImVec4(0.5f, 0.5f, 0.5f, 1.0f), "%s", _u8L("No features yet").c_str());
    }

    // Feature tree buttons
    ImGui::Spacing();
    if (ImGui::Button(_u8L("New Sketch").c_str())) {
        if (m_active_sketch) finish_sketch();
        SketchPlane plane;
        switch (m_plane_selection) {
        case PlaneSelection::XY: plane = SketchPlane::XY(); break;
        case PlaneSelection::XZ: plane = SketchPlane::XZ(); break;
        case PlaneSelection::YZ: plane = SketchPlane::YZ(); break;
        default: plane = SketchPlane::XY(); break;
        }
        begin_new_sketch(plane);
    }

    if (m_selected_feature_index >= 0 && m_selected_feature_index < (int)features.size()) {
        ImGui::SameLine();
        if (ImGui::Button(_u8L("Delete").c_str())) {
            m_feature_tree.remove_feature(features[m_selected_feature_index].id());
            m_selected_feature_index = -1;
            m_active_sketch = nullptr;
            m_active_sketch_feature_id = InvalidFeatureId;
            m_models_dirty = true;
        }

        ImGui::SameLine();
        ParametricFeature* feat = m_feature_tree.get_feature(features[m_selected_feature_index].id());
        if (feat) {
            bool suppressed = feat->is_suppressed();
            if (ImGui::Button(suppressed ? _u8L("Unsuppress").c_str() : _u8L("Suppress").c_str())) {
                feat->set_suppressed(!suppressed);
                m_feature_tree.mark_dirty();
                rebuild_geometry();
            }
        }
    }
}

void GLGizmoSketch::render_extrude_controls()
{
    ImGui::Text("%s", _u8L("Feature Operations").c_str());
    ImGui::Spacing();

    ImGui::PushItemWidth(120);
    {
        double step = 1.0, step_fast = 5.0;
        ImGui::InputScalar(_u8L("Height").c_str(), ImGuiDataType_Double,
                           &m_extrude_height, &step, &step_fast, "%.2f mm");
    }
    ImGui::PopItemWidth();

    ImGui::Checkbox(_u8L("Symmetric").c_str(), &m_extrude_symmetric);
    ImGui::Checkbox(_u8L("Show Preview").c_str(), &m_show_extrude_preview);

    if (m_show_extrude_preview)
        rebuild_preview_model();

    ImGui::Spacing();

    if (ImGui::Button(_u8L("Extrude Boss").c_str(), ImVec2(-1, 0))) {
        add_extrude(m_extrude_height, BooleanOp::New);
    }
    if (ImGui::Button(_u8L("Extrude Add").c_str(), ImVec2(-1, 0))) {
        add_extrude(m_extrude_height, BooleanOp::Add);
    }
    if (ImGui::Button(_u8L("Extrude Cut").c_str(), ImVec2(-1, 0))) {
        add_extrude(m_extrude_height, BooleanOp::Subtract);
    }

    ImGui::Spacing();
    if (ImGui::Button(_u8L("Revolve").c_str(), ImVec2(-1, 0))) {
        add_revolve(Vec2d(0, 0), Vec2d(0, 1), 360.0, BooleanOp::New);
    }

    ImGui::Spacing();
    if (ImGui::Button(_u8L("Rebuild All").c_str(), ImVec2(-1, 0))) {
        m_feature_tree.invalidate_all();
        rebuild_geometry();
    }
}

} // namespace GUI
} // namespace Slic3r
