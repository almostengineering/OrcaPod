#ifndef slic3r_GLGizmoSketch_hpp_
#define slic3r_GLGizmoSketch_hpp_

#include "GLGizmoBase.hpp"
#include "slic3r/GUI/GLModel.hpp"
#include "libslic3r/Sketch.hpp"
#include "libslic3r/ParametricFeature.hpp"

namespace Slic3r {
namespace GUI {

// Drawing tool state machine
enum class SketchToolMode : unsigned char {
    Select,     // Select/move entities
    Line,       // Draw lines
    Rectangle,  // Draw rectangles (4 lines + constraints)
    Circle,     // Draw circles
    Arc,        // Draw arcs
    Dimension,  // Add dimensional constraints
};

// Which constraint is being added
enum class ConstraintMode : unsigned char {
    None,
    Horizontal,
    Vertical,
    Coincident,
    Parallel,
    Perpendicular,
    Equal,
    Distance,
    Radius,
    Fixed,
};

class GLGizmoSketch : public GLGizmoBase
{
public:
    GLGizmoSketch(GLCanvas3D& parent, const std::string& icon_filename, unsigned int sprite_id);
    virtual ~GLGizmoSketch() = default;

    std::string get_tooltip() const override;
    bool on_mouse(const wxMouseEvent& mouse_event) override;
    void data_changed(bool is_serializing) override;

    // Access the current feature tree
    FeatureTree&       feature_tree()       { return m_feature_tree; }
    const FeatureTree& feature_tree() const { return m_feature_tree; }

    // Access the active sketch (if editing one)
    Sketch*       active_sketch()       { return m_active_sketch; }
    const Sketch* active_sketch() const { return m_active_sketch; }

    // Create a new sketch on the given plane and start editing it
    void begin_new_sketch(const SketchPlane& plane);
    // Finish editing the current sketch
    void finish_sketch();
    // Add an extrude feature for the active sketch
    void add_extrude(double height, BooleanOp op = BooleanOp::New);
    // Add a revolve feature for the active sketch
    void add_revolve(const Vec2d& axis_origin, const Vec2d& axis_dir,
                     double angle = 360.0, BooleanOp op = BooleanOp::New);

    // Rebuild the mesh from the feature tree and update the ModelVolume
    void rebuild_geometry();

protected:
    bool        on_init() override;
    std::string on_get_name() const override;
    void        on_render() override;
    bool        on_is_activable() const override;
    bool        on_is_selectable() const override;
    void        on_set_state() override;
    void        on_render_input_window(float x, float y, float bottom_limit) override;

private:
    // --- State ---
    FeatureTree      m_feature_tree;
    Sketch*          m_active_sketch{nullptr};
    FeatureId        m_active_sketch_feature_id{InvalidFeatureId};
    SketchToolMode   m_tool_mode{SketchToolMode::Line};
    ConstraintMode   m_constraint_mode{ConstraintMode::None};

    // Drawing state
    bool             m_is_drawing{false};
    Vec2d            m_draw_start{0.0, 0.0};
    Vec2d            m_current_mouse_pos_2d{0.0, 0.0};
    Vec3d            m_current_mouse_pos_3d{0.0, 0.0, 0.0};
    SketchEntityId   m_hovered_entity{InvalidEntityId};
    SketchEntityId   m_selected_entity{InvalidEntityId};

    // For constraint adding
    SketchEntityId   m_constraint_first_entity{InvalidEntityId};

    // Selection for plane picking
    enum class PlaneSelection { None, XY, XZ, YZ, Custom };
    PlaneSelection   m_plane_selection{PlaneSelection::XY};

    // --- GL rendering ---
    GLModel          m_grid_model;
    GLModel          m_sketch_lines_model;
    GLModel          m_sketch_points_model;
    GLModel          m_construction_lines_model;
    GLModel          m_constraint_icons_model;
    GLModel          m_preview_model;     // Preview of extrude/revolve
    bool             m_models_dirty{true};

    // --- Helpers ---
    // Project mouse position onto the sketch plane
    Vec2d project_mouse_to_sketch_plane(const wxMouseEvent& evt) const;
    // Rebuild GL models from sketch entities
    void  rebuild_sketch_models();
    // Rebuild the preview model (extrude preview)
    void  rebuild_preview_model();
    // Render the sketch plane grid
    void  render_sketch_plane() const;
    // Render sketch entities (lines, circles, etc.)
    void  render_sketch_entities() const;
    // Render constraint indicators
    void  render_constraints() const;
    // Render the current drawing operation (rubber-band line, etc.)
    void  render_active_draw() const;
    // Find the nearest entity to the mouse position
    SketchEntityId find_entity_near(const Vec2d& pos2d, double tolerance = 2.0) const;
    // Snap to existing points
    std::pair<bool, Vec2d> snap_to_point(const Vec2d& pos2d, double tolerance = 3.0) const;

    // --- ImGui panel sections ---
    void  render_tool_selector();
    void  render_constraint_tools();
    void  render_sketch_info();
    void  render_feature_list();
    void  render_extrude_controls();

    // --- Feature tree interaction ---
    double m_extrude_height{10.0};
    bool   m_extrude_symmetric{false};
    bool   m_show_extrude_preview{false};
    int    m_selected_feature_index{-1};
};

} // namespace GUI
} // namespace Slic3r

#endif // slic3r_GLGizmoSketch_hpp_
