#ifndef slic3r_FeatureTreePanel_hpp_
#define slic3r_FeatureTreePanel_hpp_

#include <wx/panel.h>
#include <wx/treectrl.h>
#include <wx/button.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

#include "libslic3r/ParametricFeature.hpp"

namespace Slic3r {
namespace GUI {

class GLCanvas3D;

// A sidebar panel that displays the parametric feature tree,
// similar to the feature tree in SolidWorks, Creo, Fusion 360, or Onshape.
class FeatureTreePanel : public wxPanel
{
public:
    FeatureTreePanel(wxWindow* parent, wxWindowID id = wxID_ANY);
    virtual ~FeatureTreePanel() = default;

    // Set the feature tree to display (typically from the active GLGizmoSketch)
    void set_feature_tree(FeatureTree* tree);

    // Refresh the tree display from the current feature tree data
    void rebuild_tree();

    // Get the currently selected feature ID
    FeatureId get_selected_feature_id() const { return m_selected_id; }

    // External notification that features changed
    void on_features_changed();

private:
    void create_ui();

    // Event handlers
    void on_tree_selection_changed(wxTreeEvent& evt);
    void on_tree_item_right_click(wxTreeEvent& evt);
    void on_tree_item_activated(wxTreeEvent& evt);
    void on_btn_new_sketch(wxCommandEvent& evt);
    void on_btn_delete(wxCommandEvent& evt);
    void on_btn_suppress(wxCommandEvent& evt);
    void on_btn_edit(wxCommandEvent& evt);

    // Data
    FeatureTree*  m_feature_tree{nullptr};
    FeatureId     m_selected_id{InvalidFeatureId};

    // UI elements
    wxTreeCtrl*   m_tree_ctrl{nullptr};
    wxButton*     m_btn_new_sketch{nullptr};
    wxButton*     m_btn_delete{nullptr};
    wxButton*     m_btn_suppress{nullptr};
    wxButton*     m_btn_edit{nullptr};
    wxStaticText* m_info_label{nullptr};

    // Map tree item IDs to feature IDs
    std::map<wxTreeItemId, FeatureId> m_item_to_feature;
    std::map<FeatureId, wxTreeItemId> m_feature_to_item;

    wxDECLARE_EVENT_TABLE();
};

// Custom events for feature tree interactions
wxDECLARE_EVENT(EVT_FEATURE_TREE_SELECTION_CHANGED, wxCommandEvent);
wxDECLARE_EVENT(EVT_FEATURE_TREE_EDIT_SKETCH, wxCommandEvent);
wxDECLARE_EVENT(EVT_FEATURE_TREE_DELETE_FEATURE, wxCommandEvent);

} // namespace GUI
} // namespace Slic3r

#endif // slic3r_FeatureTreePanel_hpp_
