#include "FeatureTreePanel.hpp"
#include "I18N.hpp"

#include <wx/menu.h>
#include <wx/msgdlg.h>

namespace Slic3r {
namespace GUI {

wxDEFINE_EVENT(EVT_FEATURE_TREE_SELECTION_CHANGED, wxCommandEvent);
wxDEFINE_EVENT(EVT_FEATURE_TREE_EDIT_SKETCH, wxCommandEvent);
wxDEFINE_EVENT(EVT_FEATURE_TREE_DELETE_FEATURE, wxCommandEvent);

wxBEGIN_EVENT_TABLE(FeatureTreePanel, wxPanel)
wxEND_EVENT_TABLE()

FeatureTreePanel::FeatureTreePanel(wxWindow* parent, wxWindowID id)
    : wxPanel(parent, id, wxDefaultPosition, wxDefaultSize, wxTAB_TRAVERSAL)
{
    create_ui();
}

void FeatureTreePanel::create_ui()
{
    wxBoxSizer* main_sizer = new wxBoxSizer(wxVERTICAL);

    // Header
    wxStaticText* header = new wxStaticText(this, wxID_ANY, _L("Feature Tree"));
    wxFont header_font = header->GetFont();
    header_font.MakeBold();
    header->SetFont(header_font);
    main_sizer->Add(header, 0, wxALL | wxEXPAND, 5);

    // Tree control
    m_tree_ctrl = new wxTreeCtrl(this, wxID_ANY, wxDefaultPosition,
                                  wxSize(-1, 200),
                                  wxTR_HAS_BUTTONS | wxTR_SINGLE | wxTR_NO_LINES);

    m_tree_ctrl->Bind(wxEVT_TREE_SEL_CHANGED,
        [this](wxTreeEvent& evt) { on_tree_selection_changed(evt); });
    m_tree_ctrl->Bind(wxEVT_TREE_ITEM_RIGHT_CLICK,
        [this](wxTreeEvent& evt) { on_tree_item_right_click(evt); });
    m_tree_ctrl->Bind(wxEVT_TREE_ITEM_ACTIVATED,
        [this](wxTreeEvent& evt) { on_tree_item_activated(evt); });

    main_sizer->Add(m_tree_ctrl, 1, wxALL | wxEXPAND, 5);

    // Info label
    m_info_label = new wxStaticText(this, wxID_ANY, _L("No features"));
    main_sizer->Add(m_info_label, 0, wxLEFT | wxRIGHT | wxBOTTOM, 5);

    // Button bar
    wxBoxSizer* btn_sizer = new wxBoxSizer(wxHORIZONTAL);

    m_btn_new_sketch = new wxButton(this, wxID_ANY, _L("New Sketch"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    m_btn_new_sketch->Bind(wxEVT_BUTTON,
        [this](wxCommandEvent& evt) { on_btn_new_sketch(evt); });
    btn_sizer->Add(m_btn_new_sketch, 0, wxRIGHT, 3);

    m_btn_edit = new wxButton(this, wxID_ANY, _L("Edit"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    m_btn_edit->Bind(wxEVT_BUTTON,
        [this](wxCommandEvent& evt) { on_btn_edit(evt); });
    btn_sizer->Add(m_btn_edit, 0, wxRIGHT, 3);

    m_btn_suppress = new wxButton(this, wxID_ANY, _L("Suppress"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    m_btn_suppress->Bind(wxEVT_BUTTON,
        [this](wxCommandEvent& evt) { on_btn_suppress(evt); });
    btn_sizer->Add(m_btn_suppress, 0, wxRIGHT, 3);

    m_btn_delete = new wxButton(this, wxID_ANY, _L("Delete"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
    m_btn_delete->Bind(wxEVT_BUTTON,
        [this](wxCommandEvent& evt) { on_btn_delete(evt); });
    btn_sizer->Add(m_btn_delete, 0, 0, 0);

    main_sizer->Add(btn_sizer, 0, wxALL, 5);

    SetSizerAndFit(main_sizer);

    // Initially disable buttons
    m_btn_edit->Enable(false);
    m_btn_suppress->Enable(false);
    m_btn_delete->Enable(false);
}

void FeatureTreePanel::set_feature_tree(FeatureTree* tree)
{
    m_feature_tree = tree;
    rebuild_tree();
}

void FeatureTreePanel::rebuild_tree()
{
    if (!m_tree_ctrl) return;

    m_tree_ctrl->DeleteAllItems();
    m_item_to_feature.clear();
    m_feature_to_item.clear();

    if (!m_feature_tree || m_feature_tree->is_empty()) {
        m_info_label->SetLabel(_L("No features"));
        m_btn_edit->Enable(false);
        m_btn_suppress->Enable(false);
        m_btn_delete->Enable(false);
        return;
    }

    // Root item
    wxTreeItemId root = m_tree_ctrl->AddRoot(_L("Parametric Body"));

    const auto& features = m_feature_tree->features();
    for (const auto& feat : features) {
        wxString label;

        // Type prefix icon
        switch (feat.type()) {
        case FeatureType::SketchFeature:
            label = wxString::FromUTF8("\xE2\x9C\x8F "); // pencil emoji
            break;
        case FeatureType::ExtrudeFeature:
            label = wxString::FromUTF8("\xE2\xAC\x86 "); // up arrow
            break;
        case FeatureType::RevolveFeature:
            label = wxString::FromUTF8("\xE2\x86\xBB "); // revolve symbol
            break;
        }

        label += wxString::FromUTF8(feat.name());

        if (feat.is_suppressed())
            label += _L(" (suppressed)");

        // Add details based on type
        if (feat.type() == FeatureType::ExtrudeFeature) {
            const auto& params = feat.extrude_params();
            label += wxString::Format(" [h=%.1f]", params.height);
        } else if (feat.type() == FeatureType::RevolveFeature) {
            const auto& params = feat.revolve_params();
            label += wxString::Format(wxString::FromUTF8(" [%.0f\xC2\xB0]"), params.angle_deg);
        } else if (feat.type() == FeatureType::SketchFeature) {
            const auto& sketch = feat.sketch_params().sketch;
            int n_entities    = (int)sketch.entities().size();
            int n_constraints = (int)sketch.constraints().size();
            label += wxString::Format(" [%d ent, %d cstr]", n_entities, n_constraints);
        }

        wxTreeItemId item = m_tree_ctrl->AppendItem(root, label);
        m_item_to_feature[item] = feat.id();
        m_feature_to_item[feat.id()] = item;

        // Visually indicate suppressed features
        if (feat.is_suppressed()) {
            m_tree_ctrl->SetItemTextColour(item, wxColour(150, 150, 150));
        }
    }

    m_tree_ctrl->Expand(root);

    // Update info label
    int total_features = (int)features.size();
    int suppressed = 0;
    for (const auto& f : features)
        if (f.is_suppressed()) ++suppressed;

    wxString info = wxString::Format(_L("%d features"), total_features);
    if (suppressed > 0)
        info += wxString::Format(_L(" (%d suppressed)"), suppressed);
    m_info_label->SetLabel(info);

    // Restore selection
    if (m_selected_id != InvalidFeatureId) {
        auto it = m_feature_to_item.find(m_selected_id);
        if (it != m_feature_to_item.end())
            m_tree_ctrl->SelectItem(it->second);
    }
}

void FeatureTreePanel::on_features_changed()
{
    rebuild_tree();
}

// ============================================================================
// Event Handlers
// ============================================================================

void FeatureTreePanel::on_tree_selection_changed(wxTreeEvent& evt)
{
    wxTreeItemId item = evt.GetItem();
    auto it = m_item_to_feature.find(item);
    if (it != m_item_to_feature.end()) {
        m_selected_id = it->second;
        m_btn_edit->Enable(true);
        m_btn_suppress->Enable(true);
        m_btn_delete->Enable(true);

        // Update suppress button text
        const ParametricFeature* feat = m_feature_tree ? m_feature_tree->get_feature(m_selected_id) : nullptr;
        if (feat) {
            m_btn_suppress->SetLabel(feat->is_suppressed() ? _L("Unsuppress") : _L("Suppress"));
        }

        // Fire selection event
        wxCommandEvent cmd_evt(EVT_FEATURE_TREE_SELECTION_CHANGED);
        cmd_evt.SetInt((int)m_selected_id);
        wxPostEvent(GetParent(), cmd_evt);
    } else {
        m_selected_id = InvalidFeatureId;
        m_btn_edit->Enable(false);
        m_btn_suppress->Enable(false);
        m_btn_delete->Enable(false);
    }
}

void FeatureTreePanel::on_tree_item_right_click(wxTreeEvent& evt)
{
    wxTreeItemId item = evt.GetItem();
    auto it = m_item_to_feature.find(item);
    if (it == m_item_to_feature.end()) return;

    FeatureId fid = it->second;
    m_selected_id = fid;

    const ParametricFeature* feat = m_feature_tree ? m_feature_tree->get_feature(fid) : nullptr;
    if (!feat) return;

    wxMenu menu;
    menu.Append(wxID_EDIT, _L("Edit"));
    menu.Append(wxID_DELETE, _L("Delete"));
    menu.AppendSeparator();
    menu.Append(wxID_ANY, feat->is_suppressed() ? _L("Unsuppress") : _L("Suppress"));

    int result = GetPopupMenuSelectionFromUser(menu);
    if (result == wxID_EDIT) {
        wxCommandEvent cmd_evt(EVT_FEATURE_TREE_EDIT_SKETCH);
        cmd_evt.SetInt((int)fid);
        wxPostEvent(GetParent(), cmd_evt);
    } else if (result == wxID_DELETE) {
        wxCommandEvent cmd_evt(EVT_FEATURE_TREE_DELETE_FEATURE);
        cmd_evt.SetInt((int)fid);
        wxPostEvent(GetParent(), cmd_evt);
    }
}

void FeatureTreePanel::on_tree_item_activated(wxTreeEvent& evt)
{
    // Double-click opens edit mode for the feature
    wxTreeItemId item = evt.GetItem();
    auto it = m_item_to_feature.find(item);
    if (it == m_item_to_feature.end()) return;

    wxCommandEvent cmd_evt(EVT_FEATURE_TREE_EDIT_SKETCH);
    cmd_evt.SetInt((int)it->second);
    wxPostEvent(GetParent(), cmd_evt);
}

void FeatureTreePanel::on_btn_new_sketch(wxCommandEvent& evt)
{
    // This will be handled by the parent (Plater/GLCanvas) which knows about the gizmo
    wxCommandEvent cmd_evt(EVT_FEATURE_TREE_EDIT_SKETCH);
    cmd_evt.SetInt(0); // 0 = new sketch
    wxPostEvent(GetParent(), cmd_evt);
}

void FeatureTreePanel::on_btn_delete(wxCommandEvent& evt)
{
    if (m_selected_id == InvalidFeatureId || !m_feature_tree) return;

    wxCommandEvent cmd_evt(EVT_FEATURE_TREE_DELETE_FEATURE);
    cmd_evt.SetInt((int)m_selected_id);
    wxPostEvent(GetParent(), cmd_evt);
}

void FeatureTreePanel::on_btn_suppress(wxCommandEvent& evt)
{
    if (m_selected_id == InvalidFeatureId || !m_feature_tree) return;

    ParametricFeature* feat = m_feature_tree->get_feature(m_selected_id);
    if (!feat) return;

    feat->set_suppressed(!feat->is_suppressed());
    m_feature_tree->mark_dirty();
    rebuild_tree();
}

void FeatureTreePanel::on_btn_edit(wxCommandEvent& evt)
{
    if (m_selected_id == InvalidFeatureId) return;

    wxCommandEvent cmd_evt(EVT_FEATURE_TREE_EDIT_SKETCH);
    cmd_evt.SetInt((int)m_selected_id);
    wxPostEvent(GetParent(), cmd_evt);
}

} // namespace GUI
} // namespace Slic3r
