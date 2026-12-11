#include "StatusPanel.hpp"
#include <mutex>
#include "I18N.hpp"
#include "Widgets/Label.hpp"
#include "Widgets/Button.hpp"
#include "Widgets/StepCtrl.hpp"
#include "Widgets/SideTools.hpp"

#include "BitmapCache.hpp"
#include "GUI_App.hpp"
#include "GUI.hpp"
#include "MainFrame.hpp"
#include <wx/weakref.h>
#ifdef __APPLE__
#include "CameraFullscreenMac.hpp"
#endif
#include <boost/filesystem.hpp>

#include "MsgDialog.hpp"
#include "slic3r/Utils/Http.hpp"
#include "libslic3r/Thread.hpp"
#include "DeviceErrorDialog.hpp"

#include "RecenterDialog.hpp"
#include "CalibUtils.hpp"
#include "QDTUtil.hpp"
#include <slic3r/GUI/Widgets/ProgressDialog.hpp>
#include <wx/accel.h>
#include <wx/display.h>
#include <wx/dcbuffer.h>
#include <wx/dcgraph.h>
#include <wx/frame.h>
#include <wx/mstream.h>
#include <wx/sstream.h>
#include <wx/zstream.h>
#include <wx/regex.h>
#include <wx/wx.h>
#include <wx/graphics.h>
#include <wx/mediactrl.h>

#include <algorithm>
#include <cctype>
#include <memory>

#include "DeviceCore/DevAxis.h"
#include "DeviceCore/DevBed.h"
#include "DeviceCore/DevChamber.h"
#include "DeviceCore/DevCtrl.h"
#include "DeviceCore/DevFan.h"
#include "DeviceCore/DevFilaSystem.h"
#include "DeviceCore/DevFilaSwitch.h"
#include "DeviceCore/DevLamp.h"
#include "DeviceCore/DevNozzleSystem.h"
#include "DeviceCore/DevStorage.h"

#include "DeviceCore/DevStatus.h"

#include "DeviceCore/DevConfig.h"
#include "DeviceCore/DevConfigUtil.h"
#include "DeviceCore/DevInfo.h"
#include "DeviceCore/DevManager.h"
#include "DeviceCore/DevPrintTaskInfo.h"
#include "DeviceCore/DevPrintOptions.h"
#include "DeviceTab/wgtDeviceNozzleRack.h"
//cj_2
#include "Widgets/ModelFileListView.hpp"
#include "Widgets/TimelapseFileList.hpp"
#include "Widgets/TimelapsePanelHost.hpp"


#include "PrintOptionsDialog.hpp"
#include "SafetyOptionsDialog.hpp"

#include "ThermalPreconditioningDialog.hpp"

#include <algorithm>
#include <functional>

#include <tuple>
#include <cmath>
//cj_3
#include <algorithm>
//cj_2
#include <wx/image.h>

#include <wx/url.h>
#include <wx/stream.h>
#include <wx/mstream.h>
//cj_3
#include <wx/utils.h>
//cj_3
#include "DownloadManager.hpp"

#if QDT_RELEASE_TO_PUBLIC
#include "../QIDI/P2PManager.hpp"
#include "../QIDI/QIDIFileManager.hpp"
#include "../QIDI/QIDIDeviceApi.hpp"
#include "QDSDeviceManager.hpp"
#endif

namespace Slic3r { namespace GUI {

namespace {
//cj_4 Model/timelapse download path hint: app-styled dialog (SecondaryCheckDialog), not wxMessageBox.
void show_monitor_download_notice(wxWindow* parent, const wxString& title, const wxString& message)
{
	wxWindow* dlg_parent = parent;
	if (!dlg_parent)
		dlg_parent = wxGetApp().mainframe;
	auto* dlg = new SecondaryCheckDialog(dlg_parent, wxID_ANY, title, SecondaryCheckDialog::ButtonStyle::ONLY_CONFIRM);
	dlg->m_button_ok->SetLabel(_L("OK"));
	dlg->update_text(message);
	dlg->set_message_area_width(600);
	dlg->Bind(EVT_SECONDARY_CHECK_CONFIRM, [dlg](wxCommandEvent&) { dlg->Destroy(); });
	dlg->on_show();
	dlg->Raise();
}
} // namespace

//cj_3
class RoundedToolButton : public wxPanel
{
    wxBitmap m_bmp;
    wxColour m_bg;
    wxColour m_bg_normal;
    wxColour m_bg_hover;
    wxColour m_bg_press;
    bool     m_hovered{ false };
    bool     m_pressed{ false };
    int      m_corner_radius{ 0 };

public:
    RoundedToolButton(wxWindow* parent, const wxBitmap& bmp, const wxSize& cellSize, int cornerRadius);

    void SetToolBg(const wxColour& c)
    {
        m_bg = c;
        m_bg_normal = c;
        //cj_4 Derive hover & press shades from the normal background.
        m_bg_hover = wxColour(
            static_cast<unsigned char>(std::min(255, c.Red()   + 30)),
            static_cast<unsigned char>(std::min(255, c.Green() + 30)),
            static_cast<unsigned char>(std::min(255, c.Blue()  + 30)));
        m_bg_press = wxColour(
            static_cast<unsigned char>(std::max(0, c.Red()   - 20)),
            static_cast<unsigned char>(std::max(0, c.Green() - 20)),
            static_cast<unsigned char>(std::max(0, c.Blue()  - 20)));
        Refresh();
    }

    bool Enable(bool enable = true) override
    {
        const bool r = wxPanel::Enable(enable);
        Refresh();
        return r;
    }

    void SetBitmapLabel(const wxBitmap& b)
    {
        m_bmp = b;
        Refresh();
    }

private:
    void onPaint(wxPaintEvent& evt);
    void onLeftUp(wxMouseEvent& evt);
    void onEnter(wxMouseEvent& evt);
    void onLeave(wxMouseEvent& evt);
    void onLeftDown(wxMouseEvent& evt);
};

RoundedToolButton::RoundedToolButton(wxWindow* parent, const wxBitmap& bmp, const wxSize& cellSize, int cornerRadius)
    : wxPanel(parent, wxID_ANY, wxDefaultPosition, cellSize, wxBORDER_NONE | wxFULL_REPAINT_ON_RESIZE)
    , m_bmp(bmp)
    , m_bg(196, 196, 196)
    , m_bg_normal(196, 196, 196)
    , m_bg_hover(196, 196, 196)
    , m_bg_press(196, 196, 196)
    , m_corner_radius(cornerRadius)
{
    SetMinSize(cellSize);
    SetMaxSize(cellSize);
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    Bind(wxEVT_PAINT, &RoundedToolButton::onPaint, this);
    Bind(wxEVT_LEFT_UP, &RoundedToolButton::onLeftUp, this);
    //cj_4 Hover and press feedback.
    Bind(wxEVT_ENTER_WINDOW, &RoundedToolButton::onEnter, this);
    Bind(wxEVT_LEAVE_WINDOW, &RoundedToolButton::onLeave, this);
    Bind(wxEVT_LEFT_DOWN, &RoundedToolButton::onLeftDown, this);
}

void RoundedToolButton::onPaint(wxPaintEvent&)
{
    wxPaintDC dc(this);
    const wxRect r = GetClientRect();

    const wxColour& fill_bg = m_bg;

    wxBitmap drawBmp;
    if (m_bmp.IsOk()) {
        if (IsThisEnabled()) {
            drawBmp = m_bmp;
        } else {
            wxImage img = m_bmp.ConvertToImage();
            if (img.IsOk())
                img = img.ConvertToGreyscale();
            wxBitmap grey(img);
            drawBmp = grey.IsOk() ? grey : m_bmp;
        }
    }

    int bx = 0;
    int by = 0;
    if (drawBmp.IsOk()) {
        const double cx = static_cast<double>(r.x) + (static_cast<double>(r.width) - static_cast<double>(drawBmp.GetScaledWidth())) / 2.0;
        const double cy = static_cast<double>(r.y) + (static_cast<double>(r.height) - static_cast<double>(drawBmp.GetScaledHeight())) / 2.0;
        bx = static_cast<int>(std::lround(cx));
        by = static_cast<int>(std::lround(cy));
    }

    double rx = r.x;
    double ry = r.y;
    double rw = r.width;
    double rh = r.height;
    double rr = static_cast<double>(m_corner_radius);
    if (rr > 0 && rw > 0 && rh > 0) {
        const double max_r = std::min(rw, rh) / 2.0 - 0.5;
        if (max_r > 0 && rr > max_r)
            rr = max_r;
    }

    wxColour erase_bg(248, 248, 248);
    if (wxWindow* p = GetParent())
        erase_bg = p->GetBackgroundColour();

    std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
    if (gc) {
        gc->SetAntialiasMode(wxANTIALIAS_DEFAULT);
        gc->SetPen(*wxTRANSPARENT_PEN);
        gc->SetBrush(wxBrush(erase_bg));
        gc->DrawRectangle(rx, ry, rw, rh);

        //cj_3 Inset rounded rect slightly so curve anti-aliases cleanly against the parent colour.
        const double inset = 0.5;
        const double ix = rx + inset;
        const double iy = ry + inset;
        const double iw = std::max(0.0, rw - 2.0 * inset);
        const double ih = std::max(0.0, rh - 2.0 * inset);
        double ir = rr;
        if (ir > 0.5 && iw > 0 && ih > 0) {
            const double max_ir = std::min(iw, ih) / 2.0 - 1e-3;
            ir = std::min(ir, max_ir);
            ir = std::max(0.0, ir - inset);
        }

        wxGraphicsPath path = gc->CreatePath();
        if (ir > 0.5)
            path.AddRoundedRectangle(ix, iy, iw, ih, ir);
        else
            path.AddRectangle(ix, iy, iw, ih);
        gc->SetBrush(wxBrush(fill_bg));
        gc->FillPath(path);

        if (drawBmp.IsOk())
            gc->DrawBitmap(drawBmp, bx, by, drawBmp.GetScaledWidth(), drawBmp.GetScaledHeight());
        return;
    }

    dc.SetPen(*wxTRANSPARENT_PEN);
    dc.SetBrush(wxBrush(erase_bg));
    dc.DrawRectangle(r);
    dc.SetBrush(wxBrush(fill_bg));
    if (m_corner_radius > 0)
        dc.DrawRoundedRectangle(r, m_corner_radius);
    else
        dc.DrawRectangle(r);
    if (drawBmp.IsOk())
        dc.DrawBitmap(drawBmp, bx, by, true);
}

void RoundedToolButton::onLeftUp(wxMouseEvent& e)
{
    if (!IsThisEnabled())
        return;
    //cj_4 Restore hover colour on release.
    if (m_hovered)
        m_bg = m_bg_hover;
    else
        m_bg = m_bg_normal;
    m_pressed = false;
    Refresh();
    wxCommandEvent evt(wxEVT_BUTTON, GetId());
    evt.SetEventObject(this);
    ProcessEvent(evt);
    e.Skip();
}

//cj_4 Hover: brighten the background.
void RoundedToolButton::onEnter(wxMouseEvent& evt)
{
    if (!IsThisEnabled()) { evt.Skip(); return; }
    m_hovered = true;
    if (!m_pressed)
        m_bg = m_bg_hover;
    Refresh();
    evt.Skip();
}

//cj_4 Leave: restore normal background.
void RoundedToolButton::onLeave(wxMouseEvent& evt)
{
    m_hovered = false;
    m_pressed = false;
    m_bg = m_bg_normal;
    Refresh();
    evt.Skip();
}

//cj_4 Press: darken the background.
void RoundedToolButton::onLeftDown(wxMouseEvent& evt)
{
    if (!IsThisEnabled()) { evt.Skip(); return; }
    m_pressed = true;
    m_bg = m_bg_press;
    Refresh();
    evt.Skip();
}

#define TEMP_THRESHOLD_VAL 2
#define TEMP_THRESHOLD_ALLOW_E_CTRL 170.0f

//cj1
    wxDEFINE_EVENT(EVTSET_EXTRUESION, wxCommandEvent);
    wxDEFINE_EVENT(EVTSET_BACK, wxCommandEvent);
    //cj_3
    wxDEFINE_EVENT(EVTSET_COOLER_SWITCH, wxCommandEvent);
    wxDEFINE_EVENT(EVTSET_LEVELING_ENABLE, wxCommandEvent);
    wxDEFINE_EVENT(EVTSET_AMS_ENABLE, wxCommandEvent);
    wxDEFINE_EVENT(EVTSET_CASE_LIGHT, wxCommandEvent);
    wxDEFINE_EVENT(EVTSET_BEEPER_SWITHC, wxCommandEvent);
    wxDEFINE_EVENT(EVTSET_EXTRUDER_TEMPERATURE, wxCommandEvent);
    wxDEFINE_EVENT(EVTSET_PRINT_SPEED, wxCommandEvent);
    wxDEFINE_EVENT(EVTSET_HEATERBED_TEMPERATURE, wxCommandEvent);
    wxDEFINE_EVENT(EVTSET_CHAMBER_TEMPERATURE, wxCommandEvent);
    wxDEFINE_EVENT(EVTSET_RETURN_SAFEHOME, wxCommandEvent);
    wxDEFINE_EVENT(EVTSET_X_AXIS, wxCommandEvent);
    wxDEFINE_EVENT(EVTSET_Y_AXIS, wxCommandEvent);
    wxDEFINE_EVENT(EVTSET_Z_AXIS, wxCommandEvent);
	wxDEFINE_EVENT(EVTSET_PRINT_CONTROL, wxCommandEvent);
    wxDEFINE_EVENT(EVTSET_FILAMENT_LOAD, wxCommandEvent); ///set/filament/load
	wxDEFINE_EVENT(EVTSET_FILAMENT_UNLOAD, wxCommandEvent); ///set/filament/unload
    //cj_3
    wxDEFINE_EVENT(EVTSET_FILAMENT_EJECT, wxCommandEvent); ///set/filament/unload
	wxDEFINE_EVENT(EVTSET_DEL_PRINTER_FILE, wxCommandEvent); ///del printer file cj_2
    //cj_3
	wxDEFINE_EVENT(EVTSET_DOWNLOAD_PRINTER_FILE, wxCommandEvent); //cj_2
    //cj_3
    wxDEFINE_EVENT(EVTSET_DOWNLOAD_TIMELAPSE_FILE, wxCommandEvent);
    
    // cj_4 Define exclude print object event
    wxDEFINE_EVENT(EVTSET_EXCLUDE_PRINT_OBJECT, wxCommandEvent);

//cj_4
wxDEFINE_EVENT(EVT_TIMELAPSE_PLAY_FILE, wxCommandEvent);
wxDEFINE_EVENT(EVT_TIMELAPSE_REVEAL_FILE, wxCommandEvent);
wxDEFINE_EVENT(EVT_TIMELAPSE_DOWNLOAD_ONE, wxCommandEvent);
wxDEFINE_EVENT(EVT_TIMELAPSE_REQUEST_DELETE, wxCommandEvent);
wxDEFINE_EVENT(EVT_TIMELAPSE_DELETE_UI, wxCommandEvent);

namespace {
const int (&k_print_speed_percents)[4] = DEV_PRINT_SPEED_PERCENT_TIERS;
} // namespace

/* const strings */
static const wxString NA_STR         = _L("N/A");
static const wxString TEMP_BLANK_STR = wxString("_");
static const wxFont   SWITCH_FONT    = Label::Body_10;

/* const values */
static const int bed_temp_range[2]        = {20, 120};
static const int default_champer_temp_min = 20;
static const int default_champer_temp_max = 60;

/* colors */
static const wxColour STATUS_PANEL_BG     = wxColour(238, 238, 238);
static const wxColour STATUS_TITLE_BG     = wxColour(248, 248, 248);
static const wxColour STATIC_BOX_LINE_COL = wxColour(238, 238, 238);

static const wxColour BUTTON_NORMAL1_COL = wxColour(238, 238, 238);
static const wxColour BUTTON_NORMAL2_COL = wxColour(206, 206, 206);
static const wxColour BUTTON_PRESS_COL   = wxColour(172, 172, 172);
static const wxColour BUTTON_HOVER_COL   = wxColour(68, 121, 251);  // y96

static const wxColour DISCONNECT_TEXT_COL = wxColour(171, 172, 172);
static const wxColour NORMAL_TEXT_COL     = wxColour(48, 58, 60);

class CameraFullscreenCloseButton : public wxPopupWindow
{
public:
    CameraFullscreenCloseButton(wxWindow *parent, std::function<void()> close_cb, std::function<void(bool)> hover_cb)
        : wxPopupWindow(parent, wxBORDER_NONE)
        , m_close_cb(std::move(close_cb))
        , m_hover_cb(std::move(hover_cb))
    {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        SetCursor(wxCursor(wxCURSOR_HAND));
        Bind(wxEVT_PAINT, &CameraFullscreenCloseButton::on_paint, this);
        Bind(wxEVT_ENTER_WINDOW, &CameraFullscreenCloseButton::on_enter, this);
        Bind(wxEVT_LEAVE_WINDOW, &CameraFullscreenCloseButton::on_leave, this);
        Bind(wxEVT_LEFT_UP, &CameraFullscreenCloseButton::on_left_up, this);
    }

    void set_alpha(int alpha)
    {
        m_alpha = std::clamp(alpha, 0, 255);
        Refresh();
    }

private:
    void on_paint(wxPaintEvent &)
    {
        wxAutoBufferedPaintDC paint_dc(this);
        paint_dc.SetBackground(wxBrush(wxColour(0, 0, 0, 0)));
        paint_dc.Clear();

        if (m_alpha <= 0) return;

        wxGCDC       dc(paint_dc);
        const wxSize size       = GetClientSize();
        const int    inset      = FromDIP(1);
        const int    x_pad      = FromDIP(14);
        const int    line_width = FromDIP(2);
        const int    bg_alpha   = m_hover ? std::min(255, m_alpha + 35) : m_alpha;

        dc.SetPen(*wxTRANSPARENT_PEN);
        dc.SetBrush(wxBrush(wxColour(18, 18, 18, bg_alpha)));
        dc.DrawEllipse(inset, inset, size.x - 2 * inset, size.y - 2 * inset);

        dc.SetPen(wxPen(wxColour(255, 255, 255, std::min(255, bg_alpha + 20)), line_width, wxPENSTYLE_SOLID));
        dc.DrawLine(x_pad, x_pad, size.x - x_pad, size.y - x_pad);
        dc.DrawLine(size.x - x_pad, x_pad, x_pad, size.y - x_pad);
    }

    void on_enter(wxMouseEvent &event)
    {
        m_hover = true;
        if (m_hover_cb) m_hover_cb(true);
        Refresh();
        event.Skip();
    }

    void on_leave(wxMouseEvent &event)
    {
        m_hover = false;
        if (m_hover_cb) m_hover_cb(false);
        Refresh();
        event.Skip();
    }

    void on_left_up(wxMouseEvent &)
    {
        if (m_close_cb) m_close_cb();
    }

    std::function<void()>     m_close_cb;
    std::function<void(bool)> m_hover_cb;
    int                       m_alpha{0};
    bool                      m_hover{false};
};

class CameraFullscreenFrame : public wxFrame
{
public:
    explicit CameraFullscreenFrame(StatusBasePanel *owner)
        : wxFrame(owner, wxID_ANY, _L("Camera Full Screen"), wxDefaultPosition, wxDefaultSize, wxBORDER_NONE | wxFRAME_NO_TASKBAR | wxSTAY_ON_TOP)
        , m_owner(owner)
    {
        SetBackgroundColour(*wxBLACK);
        EnableFullScreenView(true);

        m_hide_timer.SetOwner(this, wxWindow::NewControlId());
        m_fade_timer.SetOwner(this, wxWindow::NewControlId());

        auto *root_sizer = new wxBoxSizer(wxVERTICAL);
        m_video_host     = new wxPanel(this, wxID_ANY);
        m_video_host->SetBackgroundColour(*wxBLACK);
        m_video_sizer = new wxBoxSizer(wxVERTICAL);
        m_video_host->SetSizer(m_video_sizer);
        root_sizer->Add(m_video_host, 1, wxEXPAND);
        SetSizer(root_sizer);

        m_close_button = new CameraFullscreenCloseButton(
            this,
            [this] { request_close(); },
            [this](bool hover) { on_close_hover_changed(hover); });
        m_close_button->Hide();

        Bind(wxEVT_CLOSE_WINDOW, &CameraFullscreenFrame::on_close, this);
        Bind(wxEVT_ACTIVATE, &CameraFullscreenFrame::on_activate, this);
        m_escape_accel_id = wxWindow::NewControlId();
        Bind(wxEVT_MENU, &CameraFullscreenFrame::on_escape_accelerator, this, m_escape_accel_id);
        Bind(wxEVT_CHAR_HOOK, &CameraFullscreenFrame::on_char_hook, this);
        Bind(wxEVT_KEY_DOWN, &CameraFullscreenFrame::on_char_hook, this);
        Bind(wxEVT_SIZE, &CameraFullscreenFrame::on_size, this);
        Bind(wxEVT_MOTION, &CameraFullscreenFrame::on_mouse_motion, this);
        Bind(wxEVT_TIMER, &CameraFullscreenFrame::on_hide_timer, this, m_hide_timer.GetId());
        Bind(wxEVT_TIMER, &CameraFullscreenFrame::on_fade_timer, this, m_fade_timer.GetId());
        wxAcceleratorEntry entries[1];
        entries[0].Set(wxACCEL_NORMAL, WXK_ESCAPE, m_escape_accel_id);
        SetAcceleratorTable(wxAcceleratorTable(1, entries));
#ifdef __APPLE__
        m_escape_monitor = install_camera_fullscreen_escape_monitor(
            [](void *context) {
                auto *frame = static_cast<CameraFullscreenFrame *>(context);
                frame->CallAfter([frame] { frame->request_close(); });
            },
            this);
#endif
        m_video_host->Bind(wxEVT_KEY_DOWN, &CameraFullscreenFrame::on_char_hook, this);
        m_video_host->Bind(wxEVT_MOTION, &CameraFullscreenFrame::on_mouse_motion, this);
        m_close_button->Bind(wxEVT_CHAR_HOOK, &CameraFullscreenFrame::on_char_hook, this);
        m_close_button->Bind(wxEVT_KEY_DOWN, &CameraFullscreenFrame::on_char_hook, this);

        m_top_level = wxGetTopLevelParent(owner);
        if (wxWindow *top = m_top_level.get())
            top->Bind(wxEVT_CLOSE_WINDOW, &CameraFullscreenFrame::on_top_level_close, this);

        wxDisplay display(wxDisplay::GetFromWindow(owner));
        if (display.IsOk()) SetSize(display.GetGeometry());
    }

    ~CameraFullscreenFrame() override
    {
        if (wxWindow *top = m_top_level.get())
            top->Unbind(wxEVT_CLOSE_WINDOW, &CameraFullscreenFrame::on_top_level_close, this);
#ifdef __APPLE__
        restore_camera_fullscreen_presentation(m_presentation_state);
        uninstall_camera_fullscreen_escape_monitor(m_escape_monitor);
#endif
    }

    wxWindow *video_parent() const { return m_video_host; }

    void show_camera_view(bool active_monitor_only)
    {
        m_native_fullscreen = false;
        if (active_monitor_only) {
#ifdef __APPLE__
            m_presentation_state = enter_camera_fullscreen_presentation(this);
#endif
            SetSize(display_geometry_for(m_owner ? static_cast<wxWindow *>(m_owner) : this));
            Show();
#ifdef __APPLE__
            apply_camera_fullscreen_frame(this);
#else
            ShowFullScreen(true, wxFULLSCREEN_ALL);
            m_native_fullscreen = true;
#endif
        } else {
#ifdef __APPLE__
            Show();
            ShowFullScreen(true, wxFULLSCREEN_ALL);
            m_native_fullscreen = true;
#else
            SetSize(all_display_geometry());
            Show();
#endif
        }

        Raise();
        SetFocus();
    }

    void exit_camera_view()
    {
        if (m_native_fullscreen) ShowFullScreen(false);
#ifdef __APPLE__
        if (m_close_button)
            detach_camera_fullscreen_overlay(this, m_close_button);
        restore_camera_fullscreen_presentation(m_presentation_state);
        m_presentation_state = nullptr;
#endif
        if (wxWindow *top = m_top_level.get(); top && !top->IsBeingDeleted()) {
            if (auto *tlw = dynamic_cast<wxTopLevelWindow *>(top); tlw && tlw->IsIconized())
                tlw->Iconize(false);
#ifdef __APPLE__
            raise_main_window_after_camera_fullscreen(top);
#else
            top->Raise();
#endif
        }
    }

    //y84
    //void attach_media(wxMediaCtrl3 *media_ctrl)
    void attach_media(VideoPanel *media_ctrl)
    {
        m_media_ctrl = media_ctrl;
        m_saved_max_size = m_media_ctrl->GetMaxSize();
        //y84
        //m_media_ctrl->SetConstrainByAspectRatio(false)
        m_media_ctrl->SetMaxSize(wxDefaultSize);
        m_video_sizer->Add(m_media_ctrl, 1, wxEXPAND);
        m_media_ctrl->Bind(wxEVT_CHAR_HOOK, &CameraFullscreenFrame::on_char_hook, this);
        m_media_ctrl->Bind(wxEVT_KEY_DOWN, &CameraFullscreenFrame::on_char_hook, this);
        m_media_ctrl->Bind(wxEVT_MOTION, &CameraFullscreenFrame::on_mouse_motion, this);
        Layout();
        position_close_button();
        CallAfter([this] {
            show_close_button();
            // Reclaim focus so ESC works immediately without clicking
            SetFocus();
        });
    }

    void detach_media()
    {
        if (!m_media_ctrl) return;
        m_media_ctrl->Unbind(wxEVT_CHAR_HOOK, &CameraFullscreenFrame::on_char_hook, this);
        m_media_ctrl->Unbind(wxEVT_KEY_DOWN, &CameraFullscreenFrame::on_char_hook, this);
        m_media_ctrl->Unbind(wxEVT_MOTION, &CameraFullscreenFrame::on_mouse_motion, this);
        m_video_sizer->Detach(m_media_ctrl);
        //y84
        // m_media_ctrl->SetConstrainByAspectRatio(true);
        m_media_ctrl->SetMaxSize(m_saved_max_size);
        m_media_ctrl = nullptr;
    }

    void clear_owner() { m_owner = nullptr; }

private:
    void on_close(wxCloseEvent &event)
    {
        if (m_owner) {
            m_owner->close_camera_fullscreen();
            return;
        }
        event.Skip();
    }

    void on_activate(wxActivateEvent &event)
    {
        event.Skip();
        if (!event.GetActive()) {
#ifdef __WXMSW__
            ::SetWindowPos(GetHWND(), HWND_NOTOPMOST, 0, 0, 0, 0,
                           SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
#elif defined(__APPLE__)
            if (!m_native_fullscreen)
                suspend_camera_fullscreen_topmost(this);
#endif
        } else {
#ifdef __WXMSW__
            ::SetWindowPos(GetHWND(), HWND_TOPMOST, 0, 0, 0, 0,
                           SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
#elif defined(__APPLE__)
            if (!m_native_fullscreen)
                resume_camera_fullscreen_topmost(this);
#endif
        }
    }

    void on_escape_accelerator(wxCommandEvent &)
    {
        request_close();
    }

    void on_top_level_close(wxCloseEvent &event)
    {
        event.Skip();
        if (m_owner) {
            m_owner->close_camera_fullscreen();
        } else {
            Destroy();
        }
    }

    void on_char_hook(wxKeyEvent &event)
    {
        if (event.GetKeyCode() == WXK_ESCAPE) {
            request_close();
            return;
        }
        event.Skip();
    }

    void on_size(wxSizeEvent &event)
    {
        event.Skip();
        position_close_button();
    }

    void on_mouse_motion(wxMouseEvent &event)
    {
        show_close_button();
        event.Skip();
    }

    void on_hide_timer(wxTimerEvent &)
    {
        if (m_close_hover) return;
        m_fade_elapsed_ms  = 0;
        m_fade_start_alpha = m_close_alpha;
        m_fade_timer.Start(30);
    }

    void on_fade_timer(wxTimerEvent &)
    {
        if (m_close_hover) {
            m_fade_timer.Stop();
            return;
        }

        m_fade_elapsed_ms += 30;
        if (m_fade_elapsed_ms >= 300) {
            m_fade_timer.Stop();
            m_close_alpha = 0;
            m_close_button->set_alpha(m_close_alpha);
            m_close_button->Hide();
            return;
        }

        m_close_alpha = m_fade_start_alpha * (300 - m_fade_elapsed_ms) / 300;
        m_close_button->set_alpha(m_close_alpha);
    }

    void on_close_hover_changed(bool hover)
    {
        m_close_hover = hover;
        if (hover) {
            show_close_button(false);
        } else {
            start_hide_timer();
        }
    }

    void request_close()
    {
        m_hide_timer.Stop();
        m_fade_timer.Stop();
        if (m_close_button) m_close_button->Hide();
        if (m_owner) {
            m_owner->close_camera_fullscreen();
        } else {
            Close();
        }
    }

    static wxRect display_geometry_for(wxWindow *window)
    {
        const int display_index = window ? wxDisplay::GetFromWindow(window) : wxNOT_FOUND;
        if (display_index != wxNOT_FOUND) {
            wxDisplay display(static_cast<unsigned int>(display_index));
            if (display.IsOk()) return display.GetGeometry();
        }

        wxDisplay primary_display(static_cast<unsigned int>(0));
        return primary_display.IsOk() ? primary_display.GetGeometry() : wxGetClientDisplayRect();
    }

    static wxRect all_display_geometry()
    {
        wxRect             geometry;
        bool               has_geometry  = false;
        const unsigned int display_count = wxDisplay::GetCount();
        for (unsigned int i = 0; i < display_count; ++i) {
            wxDisplay display(i);
            if (!display.IsOk()) continue;
            if (!has_geometry) {
                geometry     = display.GetGeometry();
                has_geometry = true;
            } else {
                geometry.Union(display.GetGeometry());
            }
        }

        return has_geometry ? geometry : wxGetClientDisplayRect();
    }

    void show_close_button(bool reset_idle_timer = true)
    {
        if (!m_close_button) return;
        m_fade_timer.Stop();
        m_close_alpha = m_close_hover ? 225 : 185;
        m_close_button->set_alpha(m_close_alpha);
        if (!m_close_button->IsShown()) m_close_button->Show();
        position_close_button();
        m_close_button->Raise();
#ifdef __APPLE__
        attach_camera_fullscreen_overlay(this, m_close_button);
#endif
        if (reset_idle_timer && !m_close_hover) start_hide_timer();
    }

    void start_hide_timer()
    {
        m_hide_timer.Stop();
        m_hide_timer.StartOnce(3000);
    }

    void position_close_button()
    {
        if (!m_close_button) return;
        const int button_size = FromDIP(44);
        const int margin      = FromDIP(24);

        wxRect target_rect;
        wxPoint mouse_screen = wxGetMousePosition();
        int display_idx = wxDisplay::GetFromPoint(mouse_screen);
        if (display_idx != wxNOT_FOUND) {
            wxDisplay display(static_cast<unsigned int>(display_idx));
            target_rect = display.GetGeometry();
        } else {
            target_rect = wxRect(wxPoint(0, 0), GetClientSize());
            target_rect.SetPosition(ClientToScreen(wxPoint(0, 0)));
        }

        int screen_x = target_rect.GetRight() - button_size - margin;
        int screen_y = target_rect.GetTop() + margin;
        m_close_button->SetSize(wxSize(button_size, button_size));
        m_close_button->Move(wxPoint(screen_x, screen_y));
    }

    StatusBasePanel             *m_owner{nullptr};
    wxWeakRef<wxWindow>          m_top_level;
    wxPanel                     *m_video_host{nullptr};
    wxBoxSizer                  *m_video_sizer{nullptr};
    // wxMediaCtrl3                *m_media_ctrl{nullptr};
    VideoPanel                  *m_media_ctrl{nullptr};
    wxSize                       m_saved_max_size{wxDefaultSize};
    CameraFullscreenCloseButton *m_close_button{nullptr};
    wxTimer m_hide_timer;
    wxTimer m_fade_timer;
#ifdef __APPLE__
    void *m_escape_monitor{nullptr};
    void *m_presentation_state{nullptr};
#endif
    wxWindowID m_escape_accel_id{ wxID_ANY };
    int m_close_alpha{ 0 };
    int m_fade_start_alpha{ 0 };
    int m_fade_elapsed_ms{ 0 };
    bool m_close_hover{ false };
    bool m_native_fullscreen{ false };
};
static const wxColour NORMAL_FAN_TEXT_COL = wxColour(107, 107, 107);
static const wxColour WARNING_INFO_BG_COL = wxColour(255, 111, 0);
static const wxColour STAGE_TEXT_COL      = wxColour(107, 107, 107);

static const wxColour GROUP_STATIC_LINE_COL = wxColour(206, 206, 206);

/* font and foreground colors */
static const wxFont PAGE_TITLE_FONT = Label::Body_14;
// static const wxFont GROUP_TITLE_FONT = Label::sysFont(17);

static wxColour PAGE_TITLE_FONT_COL  = wxColour(107, 107, 107);
static wxColour GROUP_TITLE_FONT_COL = wxColour(172, 172, 172);
static wxColour TEXT_LIGHT_FONT_COL  = wxColour(107, 107, 107);

static wxImage fail_image;

//cj_3
/* PAGE_TITLE_HEIGHT_DIP is a logical DIP constant; call FromDIP only once at the outer level to avoid double-scaling FromDIP(PAGE_TITLE_HEIGHT). */
#define PAGE_TITLE_HEIGHT_DIP 36
#define PAGE_TITLE_HEIGHT FromDIP(PAGE_TITLE_HEIGHT_DIP)
/* Control-page title row: three tab buttons + model/timelapse toolbar margins. */
#define CONTROL_TAB_BTN_WIDTH_DIP 100
#define CONTROL_TAB_BTN_HEIGHT_DIP 28
//cj_3 RoundedToolButton corner radius (DIP) for file-list toolbar tiles; capped below half of 28 DIP side.
#define MONITOR_FILE_LIST_TOOL_BTN_CORNER_DIP 5
//cj_3 Control title row (tabs + model/timelapse tool buttons); DIP height for the full bar.
#define CONTROL_TITLE_BAR_HEIGHT_DIP 38
#define CONTROL_TITLE_BAR_HEIGHT FromDIP(CONTROL_TITLE_BAR_HEIGHT_DIP)
#define PAGE_TITLE_TEXT_WIDTH FromDIP(200)
#define PAGE_TITLE_LEFT_MARGIN FromDIP(17)
#define GROUP_TITLE_LEFT_MARGIN FromDIP(15)
#define GROUP_TITLE_LINE_MARGIN FromDIP(11)
#define GROUP_TITLE_RIGHT_MARGIN FromDIP(15)

#define NORMAL_SPACING FromDIP(5)
#define PAGE_SPACING FromDIP(10)
#define PAGE_MIN_WIDTH FromDIP(574)
#define PROGRESSBAR_HEIGHT FromDIP(8)

#define SWITCH_BUTTON_SIZE (wxSize(FromDIP(40), -1))
#define TASK_THUMBNAIL_SIZE (wxSize(FromDIP(120), FromDIP(120)))
#define TASK_BUTTON_SIZE (wxSize(FromDIP(48), FromDIP(24)))
#define TASK_BUTTON_SIZE2 (wxSize(-1, FromDIP(24)))
#define Z_BUTTON_SIZE (wxSize(FromDIP(44), FromDIP(40)))
#define MISC_BUTTON_PANEL_SIZE (wxSize(FromDIP(136), FromDIP(55)))
#define MISC_BUTTON_1FAN_SIZE (wxSize(FromDIP(132), FromDIP(51)))
#define MISC_BUTTON_2FAN_SIZE (wxSize(FromDIP(66), FromDIP(51)))
#define MISC_BUTTON_3FAN_SIZE (wxSize(FromDIP(44), FromDIP(51)))
#define TEMP_CTRL_MIN_SIZE_ALIGN_ONE_ICON (wxSize(FromDIP(125), FromDIP(52)))
#define TEMP_CTRL_MIN_SIZE_ALIGN_TWO_ICON (wxSize(FromDIP(145), FromDIP(48)))
#define AXIS_MIN_SIZE (wxSize(FromDIP(258), FromDIP(258)))
#define EXTRUDER_IMAGE_SIZE (wxSize(FromDIP(48), FromDIP(76)))

static void market_model_scoring_page(int design_id)
{
    std::string url;
    std::string country_code = GUI::wxGetApp().app_config->get_country_code();
    url                      = GUI::wxGetApp().get_model_http_url(country_code);
    if (GUI::wxGetApp().getAgent()->get_model_mall_detail_url(&url, std::to_string(design_id)) == 0) {
        //cj_5 Use token-based user ID instead of deprecated agent DLL.
        std::string user_id = GUI::wxGetApp().get_current_user_id();
        boost::algorithm::replace_first(url, "models", "u/" + user_id + "/rating");
        // Prevent user_id from containing design_id
        size_t      sign_in = url.find("/rating");
        std::string sub_url = url.substr(0, sign_in + 7);
        url.erase(0, sign_in + 7);
        boost::algorithm::replace_first(url, std::to_string(design_id), "");
        url = sub_url + url;
        try {
            if (!url.empty()) { wxLaunchDefaultBrowser(url); }
        } catch (...) {
            return;
        }
    }
}

/*************************************************
Description:Extruder
**************************************************/

ExtruderImage::ExtruderImage(wxWindow *parent, wxWindowID id, int nozzle_num, const wxPoint &pos, const wxSize &size)
{
    wxWindow::Create(parent, id, pos, wxSize(FromDIP(45), FromDIP(112)));
    SetBackgroundColour(*wxWHITE);
    m_nozzle_num = nozzle_num;
    SetSize(wxSize(FromDIP(45), FromDIP(112)));
    SetMinSize(wxSize(FromDIP(45), FromDIP(112)));
    SetMaxSize(wxSize(FromDIP(45), FromDIP(112)));

    m_pipe_filled_load              = new ScalableBitmap(this, "pipe_of_loading_selected", 50);
    m_pipe_filled_unload            = new ScalableBitmap(this, "pipe_of_unloading_selected", 50);
    m_pipe_empty_load               = new ScalableBitmap(this, "pipe_of_empty", 50);
    m_pipe_empty_unload             = new ScalableBitmap(this, "pipe_of_empty", 50);
    m_pipe_filled_load_unselected   = new ScalableBitmap(this, "pipe_of_loading_unselected", 50);
    m_pipe_filled_unload_unselected = new ScalableBitmap(this, "pipe_of_unloading_unselected", 50);
    m_pipe_empty_load_unselected    = new ScalableBitmap(this, "pipe_of_empty", 50);
    m_pipe_empty_unload_unselected  = new ScalableBitmap(this, "pipe_of_empty", 50);

    m_left_extruder_active_filled    = new ScalableBitmap(this, "left_extruder_active_filled", 62);
    m_left_extruder_active_empty     = new ScalableBitmap(this, "left_extruder_active_empty", 62);
    m_left_extruder_unactive_filled  = new ScalableBitmap(this, "left_extruder_unactive_filled", 62);
    m_left_extruder_unactive_empty   = new ScalableBitmap(this, "left_extruder_unactive_empty", 62);
    m_right_extruder_active_filled   = new ScalableBitmap(this, "right_extruder_active_filled", 62);
    m_right_extruder_active_empty    = new ScalableBitmap(this, "right_extruder_active_empty", 62);
    m_right_extruder_unactive_filled = new ScalableBitmap(this, "right_extruder_unactive_filled", 62);
    m_right_extruder_unactive_empty  = new ScalableBitmap(this, "right_extruder_unactive_empty", 62);

    m_extruder_single_nozzle_empty_load    = new ScalableBitmap(this, "monitor_extruder_empty_load", 106);
    m_extruder_single_nozzle_empty_unload  = new ScalableBitmap(this, "monitor_extruder_empty_unload", 106);
    m_extruder_single_nozzle_filled_load   = new ScalableBitmap(this, "monitor_extruder_filled_load", 106);
    m_extruder_single_nozzle_filled_unload = new ScalableBitmap(this, "monitor_extruder_filled_unload", 106);

    Bind(wxEVT_PAINT, &ExtruderImage::paintEvent, this);
}

ExtruderImage::~ExtruderImage() {}

void ExtruderImage::msw_rescale()
{
    // m_ams_extruder.SetSize(AMS_EXTRUDER_BITMAP_SIZE);
    // auto image     = m_ams_extruder.ConvertToImage();
    // m_extruder_pipe = ScalableBitmap(this, "pipe_of_extruder_control", 50);

    m_pipe_filled_load->msw_rescale();
    m_pipe_filled_unload->msw_rescale();
    m_pipe_empty_load->msw_rescale();
    m_pipe_empty_unload->msw_rescale();
    m_pipe_filled_load_unselected->msw_rescale();
    m_pipe_filled_unload_unselected->msw_rescale();
    m_pipe_empty_load_unselected->msw_rescale();
    m_pipe_empty_unload_unselected->msw_rescale();

    m_left_extruder_active_filled->msw_rescale();
    m_left_extruder_active_empty->msw_rescale();
    m_left_extruder_unactive_filled->msw_rescale();
    m_left_extruder_unactive_empty->msw_rescale();
    m_right_extruder_active_filled->msw_rescale();
    m_right_extruder_active_empty->msw_rescale();
    m_right_extruder_unactive_filled->msw_rescale();
    m_right_extruder_unactive_empty->msw_rescale();

    m_extruder_single_nozzle_empty_load->msw_rescale();
    m_extruder_single_nozzle_empty_unload->msw_rescale();
    m_extruder_single_nozzle_filled_load->msw_rescale();
    m_extruder_single_nozzle_filled_unload->msw_rescale();
    Layout();
    Refresh();
}

void ExtruderImage::setExtruderCount(int nozzle_num) { m_nozzle_num = nozzle_num; }

void ExtruderImage::setExtruderUsed(std::string loc)
{
    // current_nozzle_idx = nozzle_id;
    if (current_nozzle_loc == loc) { return; }

    current_nozzle_loc = loc;
    Refresh();
}

void ExtruderImage::update(ExtruderState single_state) { m_single_ext_state = single_state; }

void ExtruderImage::update(ExtruderState right_state, ExtruderState left_state)
{
    m_left_ext_state  = left_state;
    m_right_ext_state = right_state;
}

void ExtruderImage::paintEvent(wxPaintEvent &evt)
{
    wxPaintDC dc(this);
    render(dc);
}

void ExtruderImage::render(wxDC &dc)
{
#ifdef __WXMSW__
    wxSize     size = GetSize();
    wxMemoryDC memdc;
    wxBitmap   bmp(size.x, size.y);
    memdc.SelectObject(bmp);
    memdc.Blit({0, 0}, size, &dc, {0, 0});

    {
        wxGCDC dc2(memdc);
        doRender(dc2);
    }

    memdc.SelectObject(wxNullBitmap);
    dc.DrawBitmap(bmp, 0, 0);
#else
    doRender(dc);
#endif
}

void ExtruderImage::doRender(wxDC &dc)
{
    auto size = GetSize();
    // dc.DrawRectangle(0, FromDIP(5), size.x, size.y - FromDIP(5) - FromDIP(2));

    auto pot = wxPoint(size.x / 2, (size.y - m_pipe_filled_load->GetBmpSize().y - m_left_extruder_active_filled->GetBmpSize().y) / 2);

    if (m_nozzle_num >= 2) {
        ScalableBitmap *left_nozzle_bmp;
        ScalableBitmap *right_nozzle_bmp;
        ScalableBitmap *left_pipe_bmp;
        ScalableBitmap *right_pipe_bmp;

        switch (m_right_ext_state) {
        case Slic3r::GUI::FILLED_LOAD:
            right_pipe_bmp   = current_nozzle_loc == "right" ? m_pipe_filled_load : m_pipe_filled_load_unselected;
            right_nozzle_bmp = current_nozzle_loc == "right" ? m_right_extruder_active_filled : m_right_extruder_unactive_filled;
            break;
        case Slic3r::GUI::FILLED_UNLOAD:
            right_pipe_bmp   = current_nozzle_loc == "right" ? m_pipe_filled_unload : m_pipe_filled_unload_unselected;
            right_nozzle_bmp = current_nozzle_loc == "right" ? m_right_extruder_active_filled : m_right_extruder_unactive_filled;
            break;
        case Slic3r::GUI::EMPTY_LOAD:
            right_pipe_bmp   = current_nozzle_loc == "right" ? m_pipe_empty_load : m_pipe_empty_load_unselected;
            right_nozzle_bmp = current_nozzle_loc == "right" ? m_right_extruder_active_empty : m_right_extruder_unactive_empty;
            break;
        case Slic3r::GUI::EMPTY_UNLOAD:
            right_pipe_bmp   = current_nozzle_loc == "right" ? m_pipe_empty_unload : m_pipe_empty_unload_unselected;
            right_nozzle_bmp = current_nozzle_loc == "right" ? m_right_extruder_active_empty : m_right_extruder_unactive_empty;
            break;
        default: break;
        }

        switch (m_left_ext_state) {
        case Slic3r::GUI::FILLED_LOAD:
            left_pipe_bmp   = current_nozzle_loc == "left" ? m_pipe_filled_load : m_pipe_filled_load_unselected;
            left_nozzle_bmp = current_nozzle_loc == "left" ? m_left_extruder_active_filled : m_left_extruder_unactive_filled;
            break;
        case Slic3r::GUI::FILLED_UNLOAD:
            left_pipe_bmp   = current_nozzle_loc == "left" ? m_pipe_filled_unload : m_pipe_filled_unload_unselected;
            left_nozzle_bmp = current_nozzle_loc == "left" ? m_left_extruder_active_filled : m_left_extruder_unactive_filled;
            break;
        case Slic3r::GUI::EMPTY_LOAD:
            left_pipe_bmp   = current_nozzle_loc == "left" ? m_pipe_empty_load : m_pipe_empty_load_unselected;
            left_nozzle_bmp = current_nozzle_loc == "left" ? m_left_extruder_active_empty : m_left_extruder_unactive_empty;
            break;
        case Slic3r::GUI::EMPTY_UNLOAD:
            left_pipe_bmp   = current_nozzle_loc == "left" ? m_pipe_empty_unload : m_pipe_empty_unload_unselected;
            left_nozzle_bmp = current_nozzle_loc == "left" ? m_left_extruder_active_empty : m_left_extruder_unactive_empty;
            break;
        default: break;
        }

        left_pipe_bmp  = m_pipe_filled_load;
        right_pipe_bmp = m_pipe_filled_load;

        dc.DrawBitmap(left_pipe_bmp->bmp(), pot.x - left_nozzle_bmp->GetBmpWidth() / 2 - left_pipe_bmp->GetBmpWidth() / 2 + left_pipe_bmp->GetBmpWidth() / 5, pot.y);
        dc.DrawBitmap(left_nozzle_bmp->bmp(), pot.x - left_nozzle_bmp->GetBmpWidth(), pot.y + left_pipe_bmp->GetBmpSize().y);
        dc.DrawBitmap(right_pipe_bmp->bmp(), pot.x + right_nozzle_bmp->GetBmpWidth() / 2 - right_pipe_bmp->GetBmpWidth() / 2 - right_pipe_bmp->GetBmpWidth() / 5, pot.y);
        dc.DrawBitmap(right_nozzle_bmp->bmp(), pot.x, pot.y + right_pipe_bmp->GetBmpSize().y);
    } else {
        ScalableBitmap *nozzle_bmp = nullptr;
        switch (m_single_ext_state) {
        case Slic3r::GUI::FILLED_LOAD: nozzle_bmp = m_extruder_single_nozzle_filled_load; break;
        case Slic3r::GUI::FILLED_UNLOAD: nozzle_bmp = m_extruder_single_nozzle_filled_unload; break;
        case Slic3r::GUI::EMPTY_LOAD: nozzle_bmp = m_extruder_single_nozzle_empty_load; break;
        case Slic3r::GUI::EMPTY_UNLOAD: nozzle_bmp = m_extruder_single_nozzle_empty_unload; break;
        default: break;
        }

        if (nozzle_bmp) { dc.DrawBitmap(nozzle_bmp->bmp(), pot.x - nozzle_bmp->GetBmpWidth() / 2, (size.y - nozzle_bmp->GetBmpHeight()) / 2); }
    }
}

#define SWITCHING_STATUS_BTN_SIZE wxSize(FromDIP(25), FromDIP(26))
ExtruderSwithingStatus::ExtruderSwithingStatus(wxWindow *parent) : wxPanel(parent)
{
    m_switching_status_label = new Label(this);
    m_switching_status_label->SetFont(::Label::Body_13);
    if (parent) { m_switching_status_label->SetBackgroundColour(parent->GetBackgroundColour()); }

    StateColor e_ctrl_bg(std::pair<wxColour, int>(BUTTON_PRESS_COL, StateColor::Pressed), std::pair<wxColour, int>(BUTTON_NORMAL1_COL, StateColor::Normal));
    StateColor e_ctrl_bd(std::pair<wxColour, int>(BUTTON_HOVER_COL, StateColor::Hovered), std::pair<wxColour, int>(BUTTON_NORMAL1_COL, StateColor::Normal));

    m_button_quit = new Button(this, _CTX(L_CONTEXT("Quit", "Quit_Switching"), "Quit_Switching"), "", 0, FromDIP(22));
    m_button_quit->SetFont(::Label::Body_13);
    m_button_quit->Bind(wxEVT_BUTTON, &ExtruderSwithingStatus::on_quit, this);
    m_button_quit->SetMinSize(SWITCHING_STATUS_BTN_SIZE);
    m_button_quit->SetMaxSize(SWITCHING_STATUS_BTN_SIZE);
    m_button_quit->SetBackgroundColor(e_ctrl_bg);
    m_button_quit->SetBorderColor(e_ctrl_bd);
    m_button_quit->SetBorderWidth(2);
    if (parent) { m_button_quit->SetBackgroundColour(parent->GetBackgroundColour()); }

    m_button_retry = new Button(this, _L("Retry"), "", 0, FromDIP(22));
    m_button_retry->SetFont(::Label::Body_13);
    m_button_retry->Bind(wxEVT_BUTTON, &ExtruderSwithingStatus::on_retry, this);
    m_button_retry->SetMinSize(SWITCHING_STATUS_BTN_SIZE);
    m_button_retry->SetMaxSize(SWITCHING_STATUS_BTN_SIZE);
    m_button_retry->SetBackgroundColor(e_ctrl_bg);
    m_button_retry->SetBorderColor(e_ctrl_bd);
    m_button_retry->SetBorderWidth(2);
    if (parent) { m_button_retry->SetBackgroundColour(parent->GetBackgroundColour()); }

    wxBoxSizer *btn_sizer = new wxBoxSizer(wxHORIZONTAL);
    btn_sizer->Add(m_button_quit, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(10));
    btn_sizer->Add(m_button_retry, 0, wxALIGN_CENTER_VERTICAL, 0);

    wxBoxSizer *main_sizer = new wxBoxSizer(wxVERTICAL);
    main_sizer->Add(m_switching_status_label, 0, wxALIGN_CENTER_HORIZONTAL | wxTOP, FromDIP(10));
    main_sizer->Add(btn_sizer, 0, wxALIGN_CENTER_HORIZONTAL | wxTOP, FromDIP(10));
    SetSizer(main_sizer);

    Layout();
}

void ExtruderSwithingStatus::updateBy(MachineObject *obj)
{
    m_obj = obj;
    if (!m_obj) {
        Show(false);
    } else {
        /*do not display while command sended in a mean while*/
        if ((time(nullptr) - m_last_ctrl_time) > HOLD_TIME_6SEC) { updateBy(obj->GetExtderSystem()); }
    }
}

void ExtruderSwithingStatus::updateBy(const DevExtderSystem *ext_system)
{
    Show(ext_system->GetTotalExtderCount() > 1);
    if (!IsShown()) { return; }

    auto state = ext_system->GetSwitchState();
    {
        if (state == DevExtderSwitchState::ES_SWITCHING) {
            m_switching_status_label->SetLabel(_L("Switching..."));
            m_switching_status_label->SetForegroundColour(StateColor::darkModeColorFor("#262E30"));
            m_switching_status_label->Show(true);
        } else if (state == DevExtderSwitchState::ES_SWITCHING_FAILED) {
            m_switching_status_label->SetLabel(_L("Switching failed"));
            m_switching_status_label->SetForegroundColour(StateColor::darkModeColorFor(*wxRED));
            m_switching_status_label->Show(true);
        } else {
            m_switching_status_label->Show(false);
        }
    }

    if (state != DevExtderSwitchState::ES_SWITCHING_FAILED) {
        showQuitBtn(false);
        showRetryBtn(false);
        return;
    }

    /*can not quit if it's printing*/
    if (m_obj && !m_obj->is_in_printing() && !m_obj->is_in_printing_pause()) { showQuitBtn(true); }

    showRetryBtn(true);
}

void ExtruderSwithingStatus::showQuitBtn(bool show)
{
    if (m_button_quit->IsShown() != show) {
        m_button_quit->Show(show);
        Layout();
    }
}

void ExtruderSwithingStatus::showRetryBtn(bool show)
{
    if (m_button_retry->IsShown() != show) {
        m_button_retry->Show(show);
        Layout();
    }
}

bool ExtruderSwithingStatus::has_content_shown() const
{
    if (!IsShown()) { return false; }
    if (!m_switching_status_label->IsShown() && !m_button_quit->IsShown() && !m_button_retry->IsShown()) { return false; }

    return true;
}

void ExtruderSwithingStatus::msw_rescale()
{
    m_button_quit->SetMinSize(SWITCHING_STATUS_BTN_SIZE);
    m_button_quit->SetMaxSize(SWITCHING_STATUS_BTN_SIZE);
    m_button_retry->SetMinSize(SWITCHING_STATUS_BTN_SIZE);
    m_button_retry->SetMaxSize(SWITCHING_STATUS_BTN_SIZE);
    Layout();
}

void ExtruderSwithingStatus::on_quit(wxCommandEvent &event)
{
    Show(false);

    if (m_obj) {
        m_obj->command_ams_control("abort");
        m_last_ctrl_time = time(nullptr);
    }
}

void ExtruderSwithingStatus::on_retry(wxCommandEvent &event)
{
    Show(false);

    if (m_obj) {
        m_obj->command_ams_control("resume");
        m_last_ctrl_time = time(nullptr);
    }
}

PrintingTaskPanel::PrintingTaskPanel(wxWindow *parent, PrintingTaskType type) : wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxTAB_TRAVERSAL)
{
    m_type            = type;
    m_question_button = nullptr;
    create_panel(this);
    SetBackgroundColour(*wxWHITE);
    m_bitmap_background = ScalableBitmap(this, "thumbnail_grid", m_bitmap_thumbnail->GetSize().y);

    m_bitmap_thumbnail->Bind(wxEVT_PAINT, &PrintingTaskPanel::paint, this);
}

PrintingTaskPanel::~PrintingTaskPanel()
{
    if (m_question_button) {
        delete m_question_button;
        m_question_button = nullptr;
    }
}

void PrintingTaskPanel::create_panel(wxWindow *parent)
{
    wxBoxSizer *sizer                 = new wxBoxSizer(wxVERTICAL);
    wxBoxSizer *bSizer_printing_title = new wxBoxSizer(wxHORIZONTAL);
    //cj1
    init_bitmaps();

    m_panel_printing_title = new wxPanel(parent, wxID_ANY, wxDefaultPosition, wxSize(-1, PAGE_TITLE_HEIGHT), wxTAB_TRAVERSAL);
    m_panel_printing_title->SetBackgroundColour(StateColor::themed_surface_f8(wxGetApp().dark_mode()));

    m_staticText_printing = new wxStaticText(m_panel_printing_title, wxID_ANY, _L("Printing Progress"));
    m_staticText_printing->Wrap(-1);
    // m_staticText_printing->SetFont(PAGE_TITLE_FONT);
    m_staticText_printing->SetForegroundColour(PAGE_TITLE_FONT_COL);

    bSizer_printing_title->Add(m_staticText_printing, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, PAGE_TITLE_LEFT_MARGIN);
    bSizer_printing_title->Add(0, 0, 1, wxEXPAND, 0);

    m_panel_printing_title->SetSizer(bSizer_printing_title);
    m_panel_printing_title->Layout();
    bSizer_printing_title->Fit(m_panel_printing_title);

    m_bitmap_thumbnail = new wxStaticBitmap(parent, wxID_ANY, m_thumbnail_placeholder.bmp(), wxDefaultPosition, TASK_THUMBNAIL_SIZE, 0);
    m_bitmap_thumbnail->SetMaxSize(TASK_THUMBNAIL_SIZE);
    m_bitmap_thumbnail->SetMinSize(TASK_THUMBNAIL_SIZE);

//cj1
    //m_bitmap_thumbnail->SetBitmap();

    wxBoxSizer *bSizer_subtask_info = new wxBoxSizer(wxVERTICAL);
    wxBoxSizer *bSizer_task_name = new wxBoxSizer(wxVERTICAL);
    wxBoxSizer *bSizer_task_name_hor = new wxBoxSizer(wxHORIZONTAL);
    wxPanel    *task_name_panel      = new wxPanel(parent);

    m_staticText_subtask_value = new wxStaticText(task_name_panel, wxID_ANY, _L("N/A"), wxDefaultPosition, wxDefaultSize, wxALIGN_LEFT | wxST_ELLIPSIZE_END);
    m_staticText_subtask_value->SetMaxSize(wxSize(FromDIP(600), -1));
    m_staticText_subtask_value->Wrap(-1);
#ifdef __WXOSX_MAC__
    m_staticText_subtask_value->SetFont(::Label::Body_13);
#else
    m_staticText_subtask_value->SetFont(wxFont(13, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL, false, wxT("HarmonyOS Sans SC")));
#endif
    m_staticText_subtask_value->SetForegroundColour(wxColour(44, 44, 46));

    m_bitmap_static_use_time = new wxStaticBitmap(task_name_panel, wxID_ANY, m_bitmap_use_time.bmp(), wxDefaultPosition, wxSize(FromDIP(16), FromDIP(16)));

    m_staticText_consumption_of_time = new wxStaticText(task_name_panel, wxID_ANY, "0m", wxDefaultPosition, wxDefaultSize, 0);
    m_staticText_consumption_of_time->SetFont(::Label::Body_12);
    m_staticText_consumption_of_time->SetForegroundColour(wxColour(0x68, 0x68, 0x68));
    m_staticText_consumption_of_time->Wrap(-1);

    m_bitmap_static_use_weight = new wxStaticBitmap(task_name_panel, wxID_ANY, m_bitmap_use_weight.bmp(), wxDefaultPosition, wxSize(FromDIP(16), FromDIP(16)));
    //cj1
    m_bitmap_static_use_weight->Hide();

    m_staticText_consumption_of_weight = new wxStaticText(task_name_panel, wxID_ANY, "0g", wxDefaultPosition, wxDefaultSize, 0);
    m_staticText_consumption_of_weight->SetFont(::Label::Body_12);
    m_staticText_consumption_of_weight->SetForegroundColour(wxColour(0x68, 0x68, 0x68));
    m_staticText_consumption_of_weight->Wrap(-1);

    bSizer_task_name_hor->Add(m_staticText_subtask_value, 1, wxALL | wxEXPAND, 0);
    bSizer_task_name_hor->Add(m_bitmap_static_use_time, 0, wxALIGN_CENTER_VERTICAL, 0);
    bSizer_task_name_hor->Add(m_staticText_consumption_of_time, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, FromDIP(3));
    bSizer_task_name_hor->Add(0, 0, 0, wxLEFT, FromDIP(10));
    bSizer_task_name_hor->Add(m_bitmap_static_use_weight, 0, wxALIGN_CENTER_VERTICAL, 0);
    bSizer_task_name_hor->Add(m_staticText_consumption_of_weight, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, FromDIP(3));
    bSizer_task_name_hor->Add(0, 0, 0, wxRIGHT, FromDIP(10));

    task_name_panel->SetSizer(bSizer_task_name_hor);
    task_name_panel->Layout();
    task_name_panel->Fit();

    bSizer_task_name->Add(task_name_panel, 0, wxEXPAND, FromDIP(5));

    m_staticText_profile_value = new wxStaticText(parent, wxID_ANY, "", wxDefaultPosition, wxDefaultSize, wxALIGN_LEFT | wxST_ELLIPSIZE_END);
    m_staticText_profile_value->Wrap(-1);
#ifdef __WXOSX_MAC__
    m_staticText_profile_value->SetFont(::Label::Body_11);
#else
    m_staticText_profile_value->SetFont(wxFont(11, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL, false, wxT("HarmonyOS Sans SC")));
#endif

    m_staticText_profile_value->SetForegroundColour(0x6B6B6B);

    auto progress_lr_panel = new wxPanel(parent, wxID_ANY);
    progress_lr_panel->SetBackgroundColour(*wxWHITE);

    m_gauge_progress = new ProgressBar(progress_lr_panel, wxID_ANY, 100, wxDefaultPosition, wxDefaultSize);
    m_gauge_progress->SetValue(0);
    m_gauge_progress->SetHeight(PROGRESSBAR_HEIGHT);

    wxBoxSizer *bSizer_task_btn = new wxBoxSizer(wxHORIZONTAL);

    bSizer_task_btn->Add(FromDIP(10), 0, 0);

    StateColor white_bg(std::pair<wxColour, int>(wxColour(255, 255, 255), StateColor::Disabled), std::pair<wxColour, int>(wxColour(255, 255, 255), StateColor::Pressed),
                        std::pair<wxColour, int>(wxColour(255, 255, 255), StateColor::Hovered), std::pair<wxColour, int>(wxColour(255, 255, 255), StateColor::Enabled),
                        std::pair<wxColour, int>(wxColour(255, 255, 255), StateColor::Normal));

    std::vector<std::string> list{ "box_rfid_1", "box_rfid_2", "box_rfid_3", "box_rfid_4" };
    m_pausing_icon = new AnimaIcon(progress_lr_panel, wxID_ANY, list, "refresh_printer", 100);
    m_pausing_icon->SetMinSize(wxSize(FromDIP(20), FromDIP(20)));
    m_pausing_icon->SetToolTip(_L("Pausing"));
    m_pausing_icon->Hide();
    m_stopping_icon = new AnimaIcon(progress_lr_panel, wxID_ANY, list, "refresh_printer", 100);
    m_stopping_icon->SetMinSize(wxSize(FromDIP(20), FromDIP(20)));
    m_stopping_icon->SetToolTip(_L("Stopping"));
    m_stopping_icon->Hide();

    //cj_4
    // Parts-skip button is permanently visible and clickable in this phase.
    // The MachineObject-based gating (Hide/Enable(false) + disabled icon by
    // default, then toggled via update_partskip_button / enable_partskip_button
    // when a MachineObject reports is_support_partskip) has been removed.
    m_button_partskip = new Button(progress_lr_panel, wxEmptyString, "print_control_partskip", 0, 20, wxID_ANY);
    m_button_partskip->Enable(true);
    m_button_partskip->Show();
    m_button_partskip->SetBackgroundColor(white_bg);
    m_button_partskip->SetIcon("print_control_partskip");
    m_button_partskip->SetBorderColor(*wxWHITE);
    m_button_partskip->SetFont(Label::Body_12);
    m_button_partskip->SetCornerRadius(0);
    m_button_partskip->SetToolTip(_L("Parts Skip"));
    m_button_partskip->Bind(wxEVT_ENTER_WINDOW, [this](auto &e) { m_button_partskip->SetIcon("print_control_partskip_hover"); });
    m_button_partskip->Bind(wxEVT_LEAVE_WINDOW, [this](auto &e) { m_button_partskip->SetIcon("print_control_partskip"); });

    m_button_pause_resume = new ScalableButton(progress_lr_panel, wxID_ANY, "print_control_pause", wxEmptyString, wxDefaultSize, wxDefaultPosition, wxBU_EXACTFIT | wxNO_BORDER,
                                               true);

    m_button_pause_resume->Bind(wxEVT_ENTER_WINDOW, [this](auto &e) {
        if (m_button_pause_resume->GetToolTipText() == _L("Pause")) { m_button_pause_resume->SetBitmap_("print_control_pause_hover"); }

        if (m_button_pause_resume->GetToolTipText() == _L("Resume")) { m_button_pause_resume->SetBitmap_("print_control_resume_hover"); }
    });

    m_button_pause_resume->Bind(wxEVT_LEAVE_WINDOW, [this](auto &e) {
        auto buf = m_button_pause_resume->GetClientData();
        if (m_button_pause_resume->GetToolTipText() == _L("Pause")) { m_button_pause_resume->SetBitmap_("print_control_pause"); }

        if (m_button_pause_resume->GetToolTipText() == _L("Resume")) { m_button_pause_resume->SetBitmap_("print_control_resume"); }
    });

    m_button_abort = new ScalableButton(progress_lr_panel, wxID_ANY, "print_control_stop", wxEmptyString, wxDefaultSize, wxDefaultPosition, wxBU_EXACTFIT | wxNO_BORDER, true);
    m_button_abort->SetToolTip(_L("Stop"));

    m_button_abort->Bind(wxEVT_ENTER_WINDOW, [this](auto &e) { m_button_abort->SetBitmap_("print_control_stop_hover"); });

    m_button_abort->Bind(wxEVT_LEAVE_WINDOW, [this](auto &e) { m_button_abort->SetBitmap_("print_control_stop"); });

    wxBoxSizer *bSizer_buttons     = new wxBoxSizer(wxHORIZONTAL);
    wxBoxSizer *bSizer_text        = new wxBoxSizer(wxHORIZONTAL);
    wxBoxSizer *bSizer_finish_time = new wxBoxSizer(wxHORIZONTAL);
    wxPanel    *penel_text         = new wxPanel(progress_lr_panel);
    wxPanel    *penel_finish_time  = new wxPanel(progress_lr_panel);

    penel_text->SetBackgroundColour(*wxWHITE);
    penel_finish_time->SetBackgroundColour(*wxWHITE);

    wxBoxSizer *sizer_percent = new wxBoxSizer(wxVERTICAL);
    sizer_percent->Add(0, 0, 1, wxEXPAND, 0);

    wxBoxSizer *sizer_percent_icon = new wxBoxSizer(wxVERTICAL);
    sizer_percent_icon->Add(0, 0, 1, wxEXPAND, 0);

    m_staticText_progress_percent = new wxStaticText(penel_text, wxID_ANY, "0", wxDefaultPosition, wxDefaultSize, 0);
    m_staticText_progress_percent->SetFont(::Label::Head_18);
    m_staticText_progress_percent->SetMaxSize(wxSize(-1, FromDIP(20)));
    m_staticText_progress_percent->SetForegroundColour(wxColour(68, 121, 251)); // y96

    m_staticText_progress_percent_icon = new wxStaticText(penel_text, wxID_ANY, "%", wxDefaultPosition, wxDefaultSize, 0);
    m_staticText_progress_percent_icon->SetFont(::Label::Body_11);
    m_staticText_progress_percent_icon->SetMaxSize(wxSize(-1, FromDIP(13)));
    m_staticText_progress_percent_icon->SetForegroundColour(wxColour(68, 121, 251));    // y96

    sizer_percent->Add(m_staticText_progress_percent, 0, 0, 0);

#ifdef __WXOSX_MAC__
    sizer_percent_icon->Add(m_staticText_progress_percent_icon, 0, wxBOTTOM, FromDIP(2));
#else
    sizer_percent_icon->Add(m_staticText_progress_percent_icon, 0, 0, 0);
#endif

    m_staticText_progress_left = new wxStaticText(penel_text, wxID_ANY, L("N/A"), wxDefaultPosition, wxDefaultSize, 0);
    m_staticText_progress_left->Wrap(-1);
    m_staticText_progress_left->SetFont(wxFont(12, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL, false, wxT("HarmonyOS Sans SC")));
    m_staticText_progress_left->SetForegroundColour(wxColour(107, 107, 107));

    m_staticText_layers = new wxStaticText(penel_text, wxID_ANY, _L("Layer: N/A"));
    m_staticText_layers->SetFont(wxFont(12, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL, false, wxT("HarmonyOS Sans SC")));
    m_staticText_layers->SetForegroundColour(wxColour(107, 107, 107));
    m_staticText_layers->Hide();

    bSizer_text->Add(sizer_percent, 0, wxEXPAND, 0);
    bSizer_text->Add(sizer_percent_icon, 0, wxEXPAND, 0);
    bSizer_text->Add(0, 0, 1, wxEXPAND, 0);
    bSizer_text->Add(m_staticText_layers, 0, wxALIGN_CENTER_VERTICAL | wxALL, 0);
    bSizer_text->Add(0, 0, 0, wxLEFT, FromDIP(20));
    bSizer_text->Add(m_staticText_progress_left, 0, wxALIGN_CENTER_VERTICAL | wxALL, 0);

    m_printing_stage_panel                     = new wxPanel(penel_finish_time);
    wxBoxSizer *printingstage_vertical_sizer   = new wxBoxSizer(wxVERTICAL);
    wxBoxSizer *printingstage_horizontal_sizer = new wxBoxSizer(wxHORIZONTAL);

    m_printing_stage_underline = new wxPanel(m_printing_stage_panel);
    m_printing_stage_underline->SetMaxSize(wxSize(-1, FromDIP(1)));
    m_printing_stage_underline->SetMinSize(wxSize(-1, FromDIP(1)));
    m_printing_stage_underline->SetBackgroundColour(wxColour(146, 146, 146));
    m_printing_stage_underline->Hide();

    m_printing_stage_value = new wxStaticText(m_printing_stage_panel, wxID_ANY, "11111", wxDefaultPosition, wxDefaultSize, wxALIGN_LEFT | wxST_ELLIPSIZE_END);
    m_printing_stage_value->Wrap(-1);
    m_printing_stage_value->SetMaxSize(wxSize(FromDIP(800), -1));
#ifdef __WXOSX_MAC__
    m_printing_stage_value->SetFont(::Label::Body_11);
#else
    m_printing_stage_value->SetFont(wxFont(11, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL, false, wxT("HarmonyOS Sans SC")));
#endif
    m_printing_stage_value->SetForegroundColour(STAGE_TEXT_COL);

    m_printing_stage_value->Bind(wxEVT_LEFT_UP, &PrintingTaskPanel::on_stage_clicked, this);

    m_printing_stage_value->Bind(wxEVT_ENTER_WINDOW, [this](wxMouseEvent &event) {
        auto          *dev_manager = wxGetApp().getDeviceManager();
        MachineObject *obj         = dev_manager ? dev_manager->get_selected_machine() : nullptr;
        if (obj && obj->stage_curr == 58) {
            m_printing_stage_value->SetCursor(wxCursor(wxCURSOR_HAND));
            m_printing_stage_underline->Show();
        } else {
            m_printing_stage_value->SetCursor(wxCursor(wxCURSOR_ARROW));
            m_printing_stage_underline->Hide();
        }
        m_printing_stage_panel->Layout();
        Layout();
        event.Skip();
    });
    m_printing_stage_value->Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent &event) {
        auto          *dev_manager = wxGetApp().getDeviceManager();
        MachineObject *obj         = dev_manager ? dev_manager->get_selected_machine() : nullptr;
        if (obj && obj->stage_curr == 58) {
            m_printing_stage_value->SetCursor(wxCURSOR_ARROW);
            m_printing_stage_underline->Hide();
        }
        m_printing_stage_panel->Layout();
        Layout();
        event.Skip();
    });

    // penel_text->SetMaxSize(wxSize(FromDIP(600), -1));
    penel_text->SetSizer(bSizer_text);
    penel_text->Layout();

    // Create question button
    m_question_button = new ScalableButton(m_printing_stage_panel, wxID_ANY, "thermal_question", wxEmptyString, wxDefaultSize, wxDefaultPosition, wxBU_EXACTFIT | wxNO_BORDER,
                                           true);
    m_question_button->SetToolTip(_L("Click to view thermal preconditioning explanation"));
    m_question_button->SetBackgroundColour(wxColour(255, 255, 255));
    m_question_button->Hide(); // Hide by default
    m_question_button->Bind(wxEVT_LEFT_UP, &PrintingTaskPanel::on_stage_clicked, this);
    m_question_button->Bind(wxEVT_ENTER_WINDOW, [this](wxMouseEvent &event) {
        auto          *dev_manager = wxGetApp().getDeviceManager();
        MachineObject *obj         = dev_manager ? dev_manager->get_selected_machine() : nullptr;
        if (obj && obj->stage_curr == 58) {
            m_question_button->SetCursor(wxCursor(wxCURSOR_HAND));
            m_printing_stage_underline->Show();
        }
        event.Skip();
    });
    m_question_button->Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent &event) {
        auto          *dev_manager = wxGetApp().getDeviceManager();
        MachineObject *obj         = dev_manager ? dev_manager->get_selected_machine() : nullptr;
        if (obj && obj->stage_curr == 58) {
            m_question_button->SetCursor(wxCURSOR_ARROW);
            m_printing_stage_underline->Hide();
            event.Skip();
        }
    });

    printingstage_horizontal_sizer->Add(m_printing_stage_value, 0, wxALIGN_LEFT | wxALIGN_CENTER_VERTICAL, 0);
    printingstage_horizontal_sizer->Add(m_question_button, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, FromDIP(5));
    printingstage_vertical_sizer->Add(printingstage_horizontal_sizer, 0, wxALIGN_CENTER_VERTICAL, 0);
    printingstage_vertical_sizer->Add(m_printing_stage_underline, 0, wxEXPAND | wxALIGN_TOP, 0);
    m_printing_stage_panel->SetSizer(printingstage_vertical_sizer);

    m_staticText_finish_time = new Label(penel_finish_time);

    const wxString &finish_time_str = _L("Estimated finish time: ") + "N/A";
    m_staticText_finish_time->SetLabel(finish_time_str);
    m_staticText_finish_time->Wrap(-1);
    m_staticText_finish_time->SetFont(Label::Body_14);
    m_staticText_finish_time->SetForegroundColour(wxColour(107, 107, 107));
    m_staticText_finish_time->SetToolTip(_L("The estimated printing time for \nmulti-color models may be inaccurate."));
    m_staticText_finish_day = new RectTextPanel(penel_finish_time);
    m_staticText_finish_day->SetMinSize(wxSize(20, 20));
    m_staticText_finish_day->Hide();
    bSizer_finish_time->Add(m_printing_stage_panel, 0, wxALIGN_LEFT | wxALIGN_CENTER_VERTICAL, 0);
    bSizer_finish_time->Add(0, 0, 1, wxEXPAND, 0);
    bSizer_finish_time->Add(m_staticText_finish_time, 0, wxLEFT | wxEXPAND, 0);
    bSizer_finish_time->Add(m_staticText_finish_day, 0, wxLEFT | wxALIGN_CENTER_VERTICAL, FromDIP(10));
    // penel_finish_time->SetMaxSize(wxSize(FromDIP(600), -1));
    penel_finish_time->SetSizer(bSizer_finish_time);
    penel_finish_time->Layout();

    auto progress_lr_sizer    = new wxBoxSizer(wxHORIZONTAL);
    auto progress_left_sizer  = new wxBoxSizer(wxVERTICAL);
    auto progress_right_sizer = new wxBoxSizer(wxHORIZONTAL);

    progress_left_sizer->Add(penel_text, 0, wxEXPAND | wxALL, 0);
    progress_left_sizer->Add(m_gauge_progress, 0, wxEXPAND | wxTOP | wxBOTTOM, FromDIP(10));

    progress_left_sizer->Add(penel_finish_time, 0, wxEXPAND | wxALL, 0);
    // progress_left_sizer->SetMaxSize(wxSize(FromDIP(600), -1));

    progress_right_sizer->Add(0, 0, 0, wxEXPAND | wxLEFT, FromDIP(18));
    progress_right_sizer->Add(m_button_partskip, 0, wxALL | wxALIGN_CENTER_VERTICAL, FromDIP(0)); // 5
    progress_right_sizer->Add(0, 0, 0, wxEXPAND | wxLEFT, FromDIP(18));
    progress_right_sizer->Add(m_pausing_icon, 0, wxALL | wxALIGN_CENTER_VERTICAL, FromDIP(0));
    progress_right_sizer->Add(m_button_pause_resume, 0, wxALL | wxALIGN_CENTER_VERTICAL, FromDIP(0));
    progress_right_sizer->Add(0, 0, 0, wxEXPAND | wxLEFT, FromDIP(18));
    progress_right_sizer->Add(m_stopping_icon, 0, wxALL | wxALIGN_CENTER_VERTICAL, FromDIP(0));
    progress_right_sizer->Add(m_button_abort, 0, wxALL | wxALIGN_CENTER_VERTICAL, FromDIP(0));
    progress_right_sizer->Add(0, 0, 0, wxEXPAND | wxLEFT, FromDIP(18));

    progress_lr_sizer->Add(progress_left_sizer, 1, wxEXPAND | wxALL, 0);
    progress_lr_sizer->Add(progress_right_sizer, 0, wxEXPAND | wxALL, 0);

    progress_lr_panel->SetSizer(progress_lr_sizer);
    progress_lr_panel->SetMaxSize(wxSize(FromDIP(720), -1));

    progress_lr_panel->Layout();
    progress_lr_panel->Fit();

    bSizer_subtask_info->Add(0, 0, 0, wxEXPAND | wxTOP, FromDIP(14));
    bSizer_subtask_info->Add(bSizer_task_name, 0, wxEXPAND | wxRIGHT, FromDIP(18));
    bSizer_subtask_info->Add(m_staticText_profile_value, 0, wxEXPAND | wxTOP, FromDIP(5));
    bSizer_subtask_info->Add(progress_lr_panel, 0, wxEXPAND | wxTOP, FromDIP(5));

    m_printing_sizer = new wxBoxSizer(wxHORIZONTAL);
    m_printing_sizer->SetMinSize(wxSize(PAGE_MIN_WIDTH, -1));
    m_printing_sizer->Add(m_bitmap_thumbnail, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT | wxLEFT, FromDIP(12));
    m_printing_sizer->Add(FromDIP(8), 0, 0, wxEXPAND, 0);
    m_printing_sizer->Add(bSizer_subtask_info, 1, wxALL | wxEXPAND, 0);

    m_staticline = new wxPanel(parent, wxID_ANY);
    m_staticline->SetBackgroundColour(wxColour(238, 238, 238));
    m_staticline->Layout();
    m_staticline->Hide();

    m_panel_error_txt = new wxPanel(parent, wxID_ANY);
    m_panel_error_txt->SetBackgroundColour(*wxWHITE);

    wxBoxSizer *static_text_sizer = new wxBoxSizer(wxHORIZONTAL);

    m_error_text = new Label(m_panel_error_txt, "", LB_AUTO_WRAP);
    m_error_text->SetForegroundColour(wxColour(255, 0, 0));
    static_text_sizer->Add(m_error_text, 1, wxEXPAND | wxLEFT, FromDIP(17));

    m_button_clean = new Button(m_panel_error_txt, _L("Clear"));
    StateColor clean_bg(std::pair<wxColour, int>(wxColour(255, 255, 255), StateColor::Disabled), std::pair<wxColour, int>(wxColour(206, 206, 206), StateColor::Pressed),
                        std::pair<wxColour, int>(wxColour(238, 238, 238), StateColor::Hovered), std::pair<wxColour, int>(wxColour(255, 255, 255), StateColor::Enabled),
                        std::pair<wxColour, int>(wxColour(255, 255, 255), StateColor::Normal));
    StateColor clean_bd(std::pair<wxColour, int>(wxColour(144, 144, 144), StateColor::Disabled), std::pair<wxColour, int>(wxColour(38, 46, 48), StateColor::Enabled));
    StateColor clean_text(std::pair<wxColour, int>(wxColour(144, 144, 144), StateColor::Disabled), std::pair<wxColour, int>(wxColour(38, 46, 48), StateColor::Enabled));

    m_button_clean->SetBackgroundColor(clean_bg);
    m_button_clean->SetBorderColor(clean_bd);
    m_button_clean->SetTextColor(clean_text);
    m_button_clean->SetFont(Label::Body_10);
    m_button_clean->SetMinSize(TASK_BUTTON_SIZE2);

    static_text_sizer->Add(FromDIP(10), 0, 0, 0, 0);
    static_text_sizer->Add(m_button_clean, 0, wxALIGN_CENTRE_VERTICAL | wxRIGHT, FromDIP(5));

    m_panel_error_txt->SetSizer(static_text_sizer);
    m_panel_error_txt->Hide();

    sizer->Add(m_panel_printing_title, 0, wxEXPAND | wxALL, 0);
    sizer->Add(0, FromDIP(12), 0);
    sizer->Add(m_printing_sizer, 0, wxEXPAND | wxALL, 0);
    sizer->Add(0, 0, 0, wxTOP, FromDIP(15));
    sizer->Add(m_staticline, 0, wxEXPAND | wxALL, FromDIP(10));
    sizer->Add(m_panel_error_txt, 0, wxEXPAND | wxALL, 0);
    sizer->Add(0, FromDIP(12), 0);

    m_score_staticline = new wxPanel(parent, wxID_ANY);
    m_score_staticline->SetBackgroundColour(wxColour(238, 238, 238));
    m_score_staticline->Layout();
    m_score_staticline->Hide();
    sizer->Add(0, 0, 0, wxTOP, FromDIP(15));
    sizer->Add(m_score_staticline, 0, wxEXPAND | wxALL, FromDIP(10));
    m_request_failed_panel = new wxPanel(parent, wxID_ANY);
    m_request_failed_panel->SetBackgroundColour(*wxWHITE);
    wxBoxSizer *static_request_failed_panel_sizer = new wxBoxSizer(wxHORIZONTAL);
    m_request_failed_info                         = new wxStaticText(m_request_failed_panel, wxID_ANY,
                                                                     _L("You have completed printing the mall model, \nbut the synchronization of rating information has failed."), wxDefaultPosition,
                                                                     wxDefaultSize, 0);
    m_request_failed_info->Wrap(-1);
    m_request_failed_info->SetForegroundColour(*wxRED);
    m_request_failed_info->SetFont(::Label::Body_10);
    static_request_failed_panel_sizer->Add(m_request_failed_info, 0, wxEXPAND | wxALL, FromDIP(10));
    // y96
    StateColor btn_bg_blue(std::pair<wxColour, int>(AMS_CONTROL_DISABLE_COLOUR, StateColor::Disabled), std::pair<wxColour, int>(wxColour(95, 82, 253), StateColor::Pressed),
                            std::pair<wxColour, int>(wxColour(129, 150, 255), StateColor::Hovered), std::pair<wxColour, int>(AMS_CONTROL_BRAND_COLOUR, StateColor::Normal));
    StateColor btn_bd_blue(std::pair<wxColour, int>(AMS_CONTROL_WHITE_COLOUR, StateColor::Disabled), std::pair<wxColour, int>(AMS_CONTROL_BRAND_COLOUR, StateColor::Enabled));
    m_button_market_retry = new Button(m_request_failed_panel, _L("Retry"));
    m_button_market_retry->SetBackgroundColor(btn_bg_blue);
    m_button_market_retry->SetBorderColor(btn_bd_blue);
    m_button_market_retry->SetTextColor(wxColour("#FFFFFE"));
    m_button_market_retry->SetSize(wxSize(FromDIP(128), FromDIP(26)));
    m_button_market_retry->SetMinSize(wxSize(-1, FromDIP(26)));
    m_button_market_retry->SetCornerRadius(FromDIP(13));
    static_request_failed_panel_sizer->Add(0, 0, 1, wxEXPAND, 0);
    static_request_failed_panel_sizer->Add(m_button_market_retry, 0, wxEXPAND | wxALL, FromDIP(10));
    m_request_failed_panel->SetSizer(static_request_failed_panel_sizer);
    m_request_failed_panel->Hide();
    sizer->Add(m_request_failed_panel, 0, wxEXPAND | wxALL, FromDIP(10));

    m_score_subtask_info = new wxPanel(parent, wxID_ANY);
    m_score_subtask_info->SetBackgroundColour(*wxWHITE);

    wxBoxSizer   *static_score_sizer = new wxBoxSizer(wxVERTICAL);
    wxStaticText *static_score_text  = new wxStaticText(m_score_subtask_info, wxID_ANY, _L("How do you like this printing file?"), wxDefaultPosition, wxDefaultSize, 0);
    static_score_text->Wrap(-1);
    static_score_sizer->Add(static_score_text, 1, wxEXPAND | wxALL, FromDIP(10));
    m_has_rated_prompt = new wxStaticText(m_score_subtask_info, wxID_ANY, _L("(The model has already been rated. Your rating will overwrite the previous rating.)"),
                                          wxDefaultPosition, wxDefaultSize, 0);
    m_has_rated_prompt->Wrap(-1);
    m_has_rated_prompt->SetForegroundColour(*wxBLACK);
    m_has_rated_prompt->SetFont(::Label::Body_10);
    m_has_rated_prompt->Hide();

    m_star_count                        = 0;
    wxBoxSizer *static_score_star_sizer = new wxBoxSizer(wxHORIZONTAL);
    m_score_star.resize(5);
    for (int i = 0; i < m_score_star.size(); ++i) {
        m_score_star[i] = new ScalableButton(m_score_subtask_info, wxID_ANY, "score_star_dark", wxEmptyString, wxSize(FromDIP(26), FromDIP(26)), wxDefaultPosition,
                                             wxBU_EXACTFIT | wxNO_BORDER, true, 26);
        m_score_star[i]->SetMinSize(wxSize(FromDIP(26), FromDIP(26)));
        m_score_star[i]->SetMaxSize(wxSize(FromDIP(26), FromDIP(26)));
        m_score_star[i]->Bind(wxEVT_LEFT_DOWN, [this, i](auto &e) {
            for (int j = 0; j < m_score_star.size(); ++j) {
                ScalableBitmap light_star = ScalableBitmap(nullptr, "score_star_light", 26);
                m_score_star[j]->SetBitmap(light_star.bmp());
                if (m_score_star[j] == m_score_star[i]) {
                    m_star_count = j + 1;
                    break;
                }
            }
            for (int k = m_star_count; k < m_score_star.size(); ++k) {
                ScalableBitmap dark_star = ScalableBitmap(nullptr, "score_star_dark", 26);
                m_score_star[k]->SetBitmap(dark_star.bmp());
            }
            m_star_count_dirty = true;
            m_button_market_scoring->Enable(true);
        });
        static_score_star_sizer->Add(m_score_star[i], 1, wxEXPAND | wxLEFT, FromDIP(5));
    }

    m_button_market_scoring = new Button(m_score_subtask_info, _L("Rate"));
    m_button_market_scoring->SetBackgroundColor(btn_bg_blue);
    m_button_market_scoring->SetBorderColor(btn_bd_blue);
    m_button_market_scoring->SetTextColor(wxColour("#FFFFFE"));
    m_button_market_scoring->SetSize(wxSize(FromDIP(128), FromDIP(26)));
    m_button_market_scoring->SetMinSize(wxSize(-1, FromDIP(26)));
    m_button_market_scoring->SetCornerRadius(FromDIP(13));
    m_button_market_scoring->Enable(false);

    static_score_star_sizer->Add(0, 0, 1, wxEXPAND, 0);
    static_score_star_sizer->Add(m_button_market_scoring, 0, wxEXPAND | wxRIGHT, FromDIP(10));
    static_score_sizer->Add(static_score_star_sizer, 0, wxEXPAND, FromDIP(10));
    static_score_sizer->Add(m_has_rated_prompt, 1, wxEXPAND | wxALL, FromDIP(10));

    m_score_subtask_info->SetSizer(static_score_sizer);
    m_score_subtask_info->Layout();
    m_score_subtask_info->Hide();

    sizer->Add(m_score_subtask_info, 0, wxEXPAND | wxALL, 0);
    sizer->Add(0, FromDIP(12), 0);

    if (m_type == CALIBRATION) {
        m_panel_printing_title->Hide();
        //cj1
        //m_bitmap_thumbnail->Hide();
        task_name_panel->Hide();
        m_staticText_profile_value->Hide();
    }

    parent->SetSizer(sizer);
    parent->Layout();
    parent->Fit();
}

static wxString get_qdt_time_dhms(float time_in_secs)
{
    int days = (int) (time_in_secs / 86400.0f);
    time_in_secs -= (float) days * 86400.0f;
    int hours = (int) (time_in_secs / 3600.0f);
    time_in_secs -= (float) hours * 3600.0f;
    int minutes = (int) (time_in_secs / 60.0f);
    time_in_secs -= (float) minutes * 60.0f;

    wxString s;
    if (days > 0)
        s = wxString::Format(_L("%dday%dh%dmin%ds"), days, hours, minutes, (int) time_in_secs);
    else if (hours > 0)
        s = wxString::Format(_L("%dh%dmin%ds"), hours, minutes, (int) time_in_secs);
    else if (minutes > 0)
        s = wxString::Format(_L("%dmin%ds"), minutes, (int) time_in_secs);
    else
        s = wxString::Format(_L("%ds"), (int) time_in_secs);

    return s;
}

void PrintingTaskPanel::paint(wxPaintEvent &)
{
    if (!m_bitmap_thumbnail)
        return;
    wxPaintDC dc(m_bitmap_thumbnail);
    if (wxGetApp().dark_mode()) {
        if (m_brightness_value > 0 && m_brightness_value < SHOW_BACKGROUND_BITMAP_PIXEL_THRESHOLD) {
            dc.DrawBitmap(m_bitmap_background.bmp(), 0, 0);
            dc.SetTextForeground(*wxBLACK);
        } else
            dc.SetTextForeground(*wxWHITE);
    } else
        dc.SetTextForeground(*wxBLACK);
    wxBitmap bmp = m_thumbnail_bmp_display;
    if (bmp.IsOk()) { dc.DrawBitmap(bmp, wxPoint(0, 0)); }
    dc.SetFont(Label::Body_12);

    if (m_plate_index >= 0) {
        wxString plate_id_str = wxString::Format("%d", m_plate_index);
        dc.DrawText(plate_id_str, wxPoint(4, 4));
    }
}

void PrintingTaskPanel::set_has_reted_text(bool has_rated)
{
    if (has_rated) {
        m_has_rated_prompt->Show();
    } else {
        m_has_rated_prompt->Hide();
    }
    Layout();
}

void PrintingTaskPanel::msw_rescale()
{
    m_pausing_icon->Rescale();
    m_stopping_icon->Rescale();
    m_panel_printing_title->SetSize(wxSize(-1, FromDIP(PAGE_TITLE_HEIGHT_DIP)));
    m_printing_sizer->SetMinSize(wxSize(PAGE_MIN_WIDTH, -1));
    // m_staticText_printing->SetMinSize(wxSize(PAGE_TITLE_TEXT_WIDTH, PAGE_TITLE_HEIGHT));
    m_gauge_progress->SetHeight(PROGRESSBAR_HEIGHT);
    m_gauge_progress->Rescale();
    m_staticText_finish_day->Rescale();
    m_button_pause_resume->msw_rescale();
    m_button_abort->msw_rescale();
    m_bitmap_thumbnail->SetSize(TASK_THUMBNAIL_SIZE);

    {
        for (int i = 0; i < m_score_star.size(); ++i) {
            if (i < m_star_count) {
                ScalableBitmap light_star = ScalableBitmap(nullptr, "score_star_light", 26);
                m_score_star[i]->SetBitmap(light_star.bmp());
            } else {
                ScalableBitmap dark_star = ScalableBitmap(nullptr, "score_star_dark", 26);
                m_score_star[i]->SetBitmap(dark_star.bmp());
            }
        }

        m_button_market_scoring->Rescale();
        m_button_clean->Rescale();
        m_button_market_retry->Rescale();
    }
}

void PrintingTaskPanel::init_bitmaps()
{
    m_thumbnail_placeholder = ScalableBitmap(this, "monitor_placeholder", 120);
    m_bitmap_use_time       = ScalableBitmap(this, "print_info_time", 16);
    m_bitmap_use_weight     = ScalableBitmap(this, "print_info_weight", 16);
}

void PrintingTaskPanel::init_scaled_buttons()
{
    m_button_clean->SetMinSize(wxSize(FromDIP(48), FromDIP(24)));
    m_button_clean->SetCornerRadius(FromDIP(12));
}

void PrintingTaskPanel::error_info_reset()
{
    if (m_panel_error_txt->IsShown()) {
        m_staticline->Hide();
        m_panel_error_txt->Hide();
        m_panel_error_txt->GetParent()->Layout();
        m_error_text->SetLabel(wxEmptyString);
    }
}

void PrintingTaskPanel::show_error_msg(wxString msg)
{
    m_staticline->Show();
    m_panel_error_txt->Show();
    m_error_text->SetLabel(msg);
    Layout();
}

void PrintingTaskPanel::reset_printing_value()
{
    this->set_thumbnail_img(m_thumbnail_placeholder.bmp(), m_thumbnail_placeholder.name());
    this->set_plate_index(-1);
    update_pausing_state(false);
    update_stopping_state(false);
}

void PrintingTaskPanel::enable_partskip_button(MachineObject *obj, bool enable)
{
    
    if (!m_button_partskip) return;
    if (!enable) {
        m_button_partskip->Enable(false);
        m_button_partskip->SetIcon("print_control_partskip_disable");
    } else {
        m_button_partskip->Enable(true);
        m_button_partskip->SetIcon("print_control_partskip");
    }
}

void PrintingTaskPanel::update_pausing_state(bool enter)
{
    if (m_pausing_icon->IsPlaying() != enter) {
        if (enter) {
            m_pausing_icon->Play();
            m_pausing_icon->Show();
            m_button_pause_resume->Hide();
        } else {
            m_pausing_icon->Stop();
            m_pausing_icon->Hide();
            m_button_pause_resume->Show();
        }

        Layout();
    }
}

void PrintingTaskPanel::update_stopping_state(bool enter)
{
    if (m_stopping_icon->IsPlaying() != enter) {
        if (enter) {
            m_stopping_icon->Play();
            m_stopping_icon->Show();
            m_button_abort->Hide();
        } else {
            m_stopping_icon->Stop();
            m_stopping_icon->Hide();
            m_button_abort->Show();
        }

        Layout();
    }
}

void PrintingTaskPanel::enable_pause_resume_button(bool enable, std::string type)
{
    if (!enable) {
        m_button_pause_resume->Enable(false);

        if (type == "pause_disable") {
            m_button_pause_resume->SetBitmap_("print_control_pause_disable");
        } else if (type == "resume_disable") {
            m_button_pause_resume->SetBitmap_("print_control_resume_disable");
        }
    } else {
        m_button_pause_resume->Enable(true);
        if (type == "resume") {
            m_button_pause_resume->SetBitmap_("print_control_resume");
            if (m_button_pause_resume->GetToolTipText() != _L("Resume")) { m_button_pause_resume->SetToolTip(_L("Resume")); }
        } else if (type == "pause") {
            m_button_pause_resume->SetBitmap_("print_control_pause");
            if (m_button_pause_resume->GetToolTipText() != _L("Pause")) { m_button_pause_resume->SetToolTip(_L("Pause")); }
        }
    }
}

void PrintingTaskPanel::enable_abort_button(bool enable)
{
    if (!enable) {
        m_button_abort->Enable(false);
        m_button_abort->SetBitmap_("print_control_stop_disable");
    } else {
        m_button_abort->Enable(true);
        m_button_abort->SetBitmap_("print_control_stop");
    }
}

void PrintingTaskPanel::update_subtask_name(wxString name)
{
    if (m_staticText_subtask_value->GetLabelText() != name) { BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << ": " << name; }
    m_staticText_subtask_value->SetLabelText(name);
}

void PrintingTaskPanel::update_stage_value(wxString stage, int val)
{
	m_printing_stage_value->SetLabelText(_L(stage));
    m_gauge_progress->SetValue(val);
}

void PrintingTaskPanel::update_stage_value_with_machine(wxString stage, int val, MachineObject *obj)
{
    m_gauge_progress->SetValue(val);
    m_printing_stage_value->SetLabelText(stage);

    if (obj && obj->stage_curr == 58) {
        m_question_button->Show(); // Show question button
    } else {
        m_question_button->Hide(); // Hide question button
        m_printing_stage_underline->Hide();
    }
    m_printing_stage_panel->Layout();
    Layout();
}

void PrintingTaskPanel::on_stage_clicked(wxMouseEvent &event)
{
    auto          *dev_manager = wxGetApp().getDeviceManager();
    MachineObject *obj         = dev_manager ? dev_manager->get_selected_machine() : nullptr;

    if (obj && obj->stage_curr == 58) {
        wxWindow                    *top = wxGetTopLevelParent(this);
        ThermalPreconditioningDialog m_thermal_dialog(top ? top : this, obj->get_dev_id(), "Calculating...");
        m_thermal_dialog.ShowModal();
    }

    event.Skip();
}

void PrintingTaskPanel::update_progress_percent(wxString percent, wxString icon)
{
    m_staticText_progress_percent->SetLabelText(percent);
    m_staticText_progress_percent_icon->SetLabelText(icon);
}

void PrintingTaskPanel::update_left_time(wxString time) { m_staticText_progress_left->SetLabelText(time); }

void PrintingTaskPanel::update_finish_time(wxString finish_time)
{
    if (finish_time == "Finished") {
        m_staticText_finish_time->SetLabelText(_L("Finished"));
        if (m_staticText_finish_day->IsShown()) m_staticText_finish_day->Hide();
    } else {
        if (!finish_time.Contains('+')) {
            if (m_staticText_finish_day->IsShown()) m_staticText_finish_day->Hide();
        } else {
            int      index = finish_time.find_last_of('+');
            wxString day   = finish_time.Mid(index);
            finish_time    = finish_time.Mid(0, index);
            m_staticText_finish_day->setText(day);
            if (!day.empty()) { m_staticText_finish_day->Show(); }
        }

        wxString finish_time_str = _L("Estimated finish time: ") + finish_time;

#ifdef _WIN32
        finish_time_str += '\0'; /*github#5028 the problem occurs stable on BODY_13. Maybe this is a BUG of some fonts or windows OS. Add '0' will walk around it. FIXME*/
#endif

        if (m_staticText_finish_time->GetLabelText() != finish_time_str) {
            m_staticText_finish_time->SetLabelText(finish_time_str);
            m_staticText_finish_time->Wrap(-1);
            BOOST_LOG_TRIVIAL(info) << "PrintingTaskPanel::update_finish_time: " << Slic3r::GUI::into_u8(finish_time_str) << " Result: " << Slic3r::GUI::into_u8(m_staticText_finish_time->GetLabelText());
            Layout();
        }
    }
}

void PrintingTaskPanel::update_left_time(int mc_left_time)
{
    // update gcode progress
    wxString left_time;
    std::string right_time;
    wxString    left_time_text = NA_STR;

    try {
        bool use_12h_format = wxGetApp().app_config->get("use_12h_time_format") == "true";
        left_time  = get_qdt_monitor_time_dhm(mc_left_time);
        right_time = get_qdt_finish_time_dhm(mc_left_time, use_12h_format);
    } catch (...) {
        ;
    }

    if (!left_time.empty()) left_time_text = wxString::Format("-%s", left_time);
    update_left_time(left_time_text);
    update_finish_time(right_time);

    static int s_mc_left_time = 0;
    if (s_mc_left_time != mc_left_time) {
        BOOST_LOG_TRIVIAL(info) << "PrintingTaskPanel::update_left_time: " << mc_left_time << ", " << left_time_text << ": " << right_time;
        s_mc_left_time = mc_left_time;
    }
}

void PrintingTaskPanel::update_layers_num(bool show, wxString num)
{
    if ((show == m_staticText_layers->IsShown()) && (num == m_staticText_layers->GetLabelText())) { return; }

    if (show) {
        m_staticText_layers->Show(true);
        m_staticText_layers->SetLabelText(num);
    } else {
        m_staticText_layers->Show(false);
        m_staticText_layers->SetLabelText(num);
    }
}

void PrintingTaskPanel::show_priting_use_info(bool show, wxString time /*= wxEmptyString*/, wxString weight /*= wxEmptyString*/)
{
    if (show) {
        if (!m_staticText_consumption_of_time->IsShown()) {
        //cj1
            //m_bitmap_static_use_time->Show();
            //m_staticText_consumption_of_time->Show();
        }

        if (!m_staticText_consumption_of_weight->IsShown()) {
        //cj1
            //m_bitmap_static_use_weight->Show();
            //m_staticText_consumption_of_weight->Show();
        }

        m_staticText_consumption_of_time->SetLabelText(time);
        m_staticText_consumption_of_weight->SetLabelText(weight);
    } else {
        m_staticText_consumption_of_time->SetLabelText("0m");
        m_staticText_consumption_of_weight->SetLabelText("0g");
        if (m_staticText_consumption_of_time->IsShown()) {
            m_bitmap_static_use_time->Hide();
            m_staticText_consumption_of_time->Hide();
        }

        if (m_staticText_consumption_of_weight->IsShown()) {
            m_bitmap_static_use_weight->Hide();
            m_staticText_consumption_of_weight->Hide();
        }
    }
}

void PrintingTaskPanel::show_profile_info(bool show, wxString profile /*= wxEmptyString*/)
{
    if (show) {
        if (!m_staticText_profile_value->IsShown()) { m_staticText_profile_value->Show(); }
        m_staticText_profile_value->SetLabelText(profile);
    } else {
        m_staticText_profile_value->SetLabelText(wxEmptyString);
        m_staticText_profile_value->Hide();
    }
}

// the API will buff the bmp and bmp_name
// when bmp_name is empty, the API will replace the image on force
void PrintingTaskPanel::set_thumbnail_img(const wxBitmap &bmp, const std::string &bmp_name)
{
    if (!bmp_name.empty() && m_thumbnail_bmp_display_name == bmp_name) { return; }

    m_thumbnail_bmp_display_name = bmp_name;
    m_thumbnail_bmp_display      = bmp;
    if (m_bitmap_thumbnail && bmp.IsOk()) {
        m_bitmap_thumbnail->SetBitmap(bmp);
    }
    Refresh();
}

void PrintingTaskPanel::set_plate_index(int plate_idx) { m_plate_index = plate_idx; }

void PrintingTaskPanel::market_scoring_show(bool show)
{
    m_score_staticline->Show(show);
    m_score_subtask_info->Show(show);
}

bool PrintingTaskPanel::is_market_scoring_show()
{
    return m_score_subtask_info->IsShown();
}

void PrintingTaskPanel::set_star_count(int star_count)
{
    m_star_count = star_count;

    for (int i = 0; i < m_score_star.size(); ++i) {
        if (i < star_count) {
            ScalableBitmap light_star = ScalableBitmap(nullptr, "score_star_light", 26);
            m_score_star[i]->SetBitmap(light_star.bmp());
        } else {
            ScalableBitmap dark_star = ScalableBitmap(nullptr, "score_star_dark", 26);
            m_score_star[i]->SetBitmap(dark_star.bmp());
        }
    }
}

StatusBasePanel::StatusBasePanel(wxWindow *parent, wxWindowID id, const wxPoint &pos, const wxSize &size, long style, const wxString &name)
    : wxScrolledWindow(parent, id, pos, size, wxHSCROLL | wxVSCROLL)
{
    this->SetScrollRate(25, 25);
    Slic3r::DeviceManager *dev = Slic3r::GUI::wxGetApp().getDeviceManager();
    if (!dev) return;
    obj = dev->get_selected_machine();

    init_bitmaps();

    this->SetBackgroundColour(wxColour(0xEE, 0xEE, 0xEE));

    wxBoxSizer *bSizer_status = new wxBoxSizer(wxVERTICAL);

    auto m_panel_separotor_top = new wxPanel(this, wxID_ANY, wxDefaultPosition, wxSize(-1, PAGE_SPACING), wxTAB_TRAVERSAL);
    m_panel_separotor_top->SetBackgroundColour(STATUS_PANEL_BG);

    bSizer_status->Add(m_panel_separotor_top, 0, wxEXPAND | wxALL, 0);

    wxBoxSizer *bSizer_status_below = new wxBoxSizer(wxHORIZONTAL);

    auto m_panel_separotor_left = new wxPanel(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxTAB_TRAVERSAL);
    m_panel_separotor_left->SetBackgroundColour(STATUS_PANEL_BG);
    m_panel_separotor_left->SetMinSize(wxSize(PAGE_SPACING, -1));

    bSizer_status_below->Add(m_panel_separotor_left, 0, wxEXPAND | wxALL, 0);

    wxBoxSizer *bSizer_left = new wxBoxSizer(wxVERTICAL);

    auto m_monitoring_sizer = create_monitoring_page();
    bSizer_left->Add(m_monitoring_sizer, 1, wxEXPAND | wxALL, 0);

    auto m_panel_separotor1 = new wxPanel(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxTAB_TRAVERSAL);
    m_panel_separotor1->SetBackgroundColour(STATUS_PANEL_BG);
    m_panel_separotor1->SetMinSize(wxSize(-1, PAGE_SPACING));
    m_panel_separotor1->SetMaxSize(wxSize(-1, PAGE_SPACING));
    m_monitoring_sizer->Add(m_panel_separotor1, 0, wxEXPAND, 0);

    m_project_task_panel = new PrintingTaskPanel(this, PrintingTaskType::PRINGINT);
    m_project_task_panel->init_bitmaps();
    m_monitoring_sizer->Add(m_project_task_panel, 0, wxALL | wxEXPAND, 0);

    //    auto m_panel_separotor2 = new wxPanel(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxTAB_TRAVERSAL);
    //    m_panel_separotor2->SetBackgroundColour(STATUS_PANEL_BG);
    //    m_panel_separotor2->SetMinSize(wxSize(-1, PAGE_SPACING));
    //    bSizer_left->Add(m_panel_separotor2, 1, wxEXPAND, 0);

    bSizer_status_below->Add(bSizer_left, 1, wxALL | wxEXPAND, 0);

    auto m_panel_separator_middle = new wxPanel(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE | wxTAB_TRAVERSAL);
    m_panel_separator_middle->SetBackgroundColour(STATUS_PANEL_BG);
    m_panel_separator_middle->SetMinSize(wxSize(PAGE_SPACING, -1));

    bSizer_status_below->Add(m_panel_separator_middle, 0, wxEXPAND | wxALL, 0);

//y76
    wxBoxSizer *bSizer_right_vertical = new wxBoxSizer(wxVERTICAL);

    m_machine_ctrl_panel = new wxPanel(this);
    m_machine_ctrl_panel->SetBackgroundColour(*wxWHITE);
    m_machine_ctrl_panel->SetDoubleBuffered(true);
    auto m_machine_control = create_machine_control_page(m_machine_ctrl_panel);
    m_machine_ctrl_panel->SetSizer(m_machine_control);
    m_machine_ctrl_panel->Layout();
    m_machine_control->Fit(m_machine_ctrl_panel);

//y76
    bSizer_right_vertical->Add(m_machine_ctrl_panel, 0, wxEXPAND | wxALL, 0);
    bSizer_status_below->Add(bSizer_right_vertical, 0, wxALL, 0);
//y76

    m_panel_separator_right = new wxPanel(this, wxID_ANY, wxDefaultPosition, wxSize(PAGE_SPACING, -1), wxTAB_TRAVERSAL);
    m_panel_separator_right->SetBackgroundColour(STATUS_PANEL_BG);

    bSizer_status_below->Add(m_panel_separator_right, 0, wxEXPAND | wxALL, 0);

    bSizer_status->Add(bSizer_status_below, 1, wxALL | wxEXPAND, 0);

    m_panel_separotor_bottom = new wxPanel(this, wxID_ANY, wxDefaultPosition, wxSize(-1, PAGE_SPACING), wxTAB_TRAVERSAL);
    m_panel_separotor_bottom->SetBackgroundColour(STATUS_PANEL_BG);

    bSizer_status->Add(m_panel_separotor_bottom, 0, wxEXPAND | wxALL, 0);

    tabSiwtch(m_control_tab, m_control_panel);
    this->SetSizerAndFit(bSizer_status);
    this->Layout();
}

StatusBasePanel::~StatusBasePanel()
{
    close_camera_fullscreen();
    delete m_media_play_ctrl;
}

bool StatusBasePanel::can_show_camera_fullscreen() const { return m_media_ctrl != nullptr && IsShownOnScreen(); }

bool StatusBasePanel::is_camera_fullscreen() const { return m_camera_fullscreen_frame != nullptr; }

void StatusBasePanel::toggle_camera_fullscreen()
{
    if (is_camera_fullscreen()) {
        close_camera_fullscreen();
    } else {
        show_camera_fullscreen();
    }
}

void StatusBasePanel::show_camera_fullscreen()
{
    if (!can_show_camera_fullscreen() || m_camera_fullscreen_frame || !m_camera_media_sizer) return;

    m_camera_fullscreen_frame = new CameraFullscreenFrame(this);

    // Insert a black placeholder so the sizer does not collapse
    m_camera_placeholder = new wxPanel(this, wxID_ANY);
    m_camera_placeholder->SetBackgroundColour(*wxBLACK);
    m_camera_media_sizer->Replace(m_media_ctrl, m_camera_placeholder);

    m_media_ctrl->Reparent(m_camera_fullscreen_frame->video_parent());
    m_camera_fullscreen_frame->attach_media(m_media_ctrl);

    Layout();
    Refresh();

    const bool active_monitor_only = wxGetApp().app_config == nullptr || wxGetApp().app_config->get_bool("camera_fullscreen_active_monitor_only");
    m_camera_fullscreen_frame->show_camera_view(active_monitor_only);
}

void StatusBasePanel::close_camera_fullscreen()
{
    if (!m_camera_fullscreen_frame) return;

    CameraFullscreenFrame *frame = m_camera_fullscreen_frame;
    m_camera_fullscreen_frame    = nullptr;
    frame->clear_owner();
    frame->detach_media();

    m_media_ctrl->Reparent(this);
    if (m_camera_placeholder) {
        m_camera_media_sizer->Replace(m_camera_placeholder, m_media_ctrl);
        m_camera_placeholder->Destroy();
        m_camera_placeholder = nullptr;
    } else {
        m_camera_media_sizer->Insert(1, m_media_ctrl, 1, wxEXPAND | wxALL, 0);
    }
    Layout();
    Refresh();

    frame->exit_camera_view();
    frame->Destroy();
}

void StatusBasePanel::on_camera_fullscreen(wxMouseEvent &event)
{
    if (m_camera_fullscreen_button)
        m_camera_fullscreen_button->reset_hover();
    toggle_camera_fullscreen();
    event.Skip();
}

void StatusBasePanel::init_bitmaps()
{
    static Slic3r::GUI::BitmapCache cache;
    m_bitmap_item_prediction = create_scaled_bitmap("monitor_item_prediction", nullptr, 16);
    m_bitmap_item_cost       = create_scaled_bitmap("monitor_item_cost", nullptr, 16);
    m_bitmap_item_print      = create_scaled_bitmap("monitor_item_print", nullptr, 18);
    m_bitmap_axis_home       = ScalableBitmap(this, "monitor_axis_home", 32);
    m_bitmap_lamp_on         = ScalableBitmap(this, "monitor_lamp_on", 24);
    m_bitmap_lamp_off        = ScalableBitmap(this, "monitor_lamp_off", 24);
    m_bitmap_fan_on          = ScalableBitmap(this, "monitor_fan_on", 22);
    m_bitmap_fan_off         = ScalableBitmap(this, "monitor_fan_off", 22);
    m_bitmap_speed           = ScalableBitmap(this, "monitor_speed", 24);
    m_bitmap_speed_active    = ScalableBitmap(this, "monitor_speed_active", 24);

    m_thumbnail_brokenimg = ScalableBitmap(this, "monitor_brokenimg", 120);
    m_thumbnail_sdcard    = ScalableBitmap(this, "monitor_sdcard_thumbnail", 120);
    // m_bitmap_camera          = create_scaled_bitmap("monitor_camera", nullptr, 18);
    m_bitmap_extruder_empty_load    = *cache.load_png("monitor_extruder_empty_load", FromDIP(28), FromDIP(70), false, false);
    m_bitmap_extruder_filled_load   = *cache.load_png("monitor_extruder_filled_load", FromDIP(28), FromDIP(70), false, false);
    m_bitmap_extruder_empty_unload  = *cache.load_png("monitor_extruder_empty_unload", FromDIP(28), FromDIP(70), false, false);
    m_bitmap_extruder_filled_unload = *cache.load_png("monitor_extruder_filled_unload", FromDIP(28), FromDIP(70), false, false);

    m_bitmap_sdcard_state_abnormal = ScalableBitmap(this, wxGetApp().dark_mode() ? "sdcard_state_abnormal_dark" : "sdcard_state_abnormal", 20);
    m_bitmap_sdcard_state_normal   = ScalableBitmap(this, wxGetApp().dark_mode() ? "sdcard_state_normal_dark" : "sdcard_state_normal", 20);
    m_bitmap_sdcard_state_no       = ScalableBitmap(this, wxGetApp().dark_mode() ? "sdcard_state_no_dark" : "sdcard_state_no", 20);
    m_bitmap_recording_on          = ScalableBitmap(this, wxGetApp().dark_mode() ? "monitor_recording_on_dark" : "monitor_recording_on", 20);
    m_bitmap_recording_off         = ScalableBitmap(this, wxGetApp().dark_mode() ? "monitor_recording_off_dark" : "monitor_recording_off", 20);
    m_bitmap_timelapse_on          = ScalableBitmap(this, wxGetApp().dark_mode() ? "monitor_timelapse_on_dark" : "monitor_timelapse_on", 20);
    m_bitmap_timelapse_off         = ScalableBitmap(this, wxGetApp().dark_mode() ? "monitor_timelapse_off_dark" : "monitor_timelapse_off", 20);
    m_bitmap_vcamera_on            = ScalableBitmap(this, wxGetApp().dark_mode() ? "monitor_vcamera_on_dark" : "monitor_vcamera_on", 20);
    m_bitmap_vcamera_off           = ScalableBitmap(this, wxGetApp().dark_mode() ? "monitor_vcamera_off_dark" : "monitor_vcamera_off", 20);
}

wxBoxSizer *StatusBasePanel::create_monitoring_page()
{
    wxBoxSizer *sizer = new wxBoxSizer(wxVERTICAL);

    m_panel_monitoring_title = new wxPanel(this, wxID_ANY, wxDefaultPosition, wxSize(-1, PAGE_TITLE_HEIGHT), wxTAB_TRAVERSAL);
    //cj_5 Match HMSDialog page_bg.
    m_panel_monitoring_title->SetBackgroundColour(
        wxGetApp().dark_mode() ? wxColour(45, 45, 49) : wxColour(245, 245, 248));

    wxBoxSizer *bSizer_monitoring_title;
    bSizer_monitoring_title = new wxBoxSizer(wxHORIZONTAL);

    m_staticText_monitoring = new Label(m_panel_monitoring_title, _L("Camera"));
    m_staticText_monitoring->Wrap(-1);
    // m_staticText_monitoring->SetFont(PAGE_TITLE_FONT);
    m_staticText_monitoring->SetForegroundColour(PAGE_TITLE_FONT_COL);
    bSizer_monitoring_title->Add(m_staticText_monitoring, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, PAGE_TITLE_LEFT_MARGIN);

    bSizer_monitoring_title->Add(FromDIP(13), 0, 0, 0);
    bSizer_monitoring_title->AddStretchSpacer();

    m_staticText_timelapse = new wxStaticText(m_panel_monitoring_title, wxID_ANY, _L("Timelapse"), wxDefaultPosition, wxDefaultSize, 0);
    m_staticText_timelapse->Wrap(-1);
    m_staticText_timelapse->Hide();
    bSizer_monitoring_title->Add(m_staticText_timelapse, 0, wxALIGN_CENTER_VERTICAL | wxALL, FromDIP(5));

    m_mqtt_source = new wxStaticText(m_panel_monitoring_title, wxID_ANY, "MqttSource", wxDefaultPosition, wxDefaultSize, 0);
    m_mqtt_source->Wrap(-1);
    m_mqtt_source->Hide();
    bSizer_monitoring_title->Add(m_mqtt_source, 0, wxALIGN_CENTER_VERTICAL | wxALL, FromDIP(5));

    m_bmToggleBtn_timelapse = new SwitchButton(m_panel_monitoring_title);
    m_bmToggleBtn_timelapse->SetMinSize(SWITCH_BUTTON_SIZE);
    m_bmToggleBtn_timelapse->Hide();
    bSizer_monitoring_title->Add(m_bmToggleBtn_timelapse, 0, wxALIGN_CENTER_VERTICAL | wxALL, FromDIP(5));

    //m_bitmap_camera_img = new wxStaticBitmap(m_panel_monitoring_title, wxID_ANY, m_bitmap_camera , wxDefaultPosition, wxSize(FromDIP(32), FromDIP(18)), 0);
    //m_bitmap_camera_img->SetMinSize(wxSize(FromDIP(32), FromDIP(18)));
    //bSizer_monitoring_title->Add(m_bitmap_camera_img, 0, wxALIGN_CENTER_VERTICAL | wxALL, FromDIP(5));

    m_bitmap_sdcard_img = new wxStaticBitmap(m_panel_monitoring_title, wxID_ANY, wxNullBitmap, wxDefaultPosition, wxSize(FromDIP(38), FromDIP(24)), 0);
    m_bitmap_sdcard_img->SetMinSize(wxSize(FromDIP(38), FromDIP(24)));

    m_bitmap_timelapse_img = new wxStaticBitmap(m_panel_monitoring_title, wxID_ANY, wxNullBitmap, wxDefaultPosition, wxSize(FromDIP(38), FromDIP(24)), 0);
    m_bitmap_timelapse_img->SetMinSize(wxSize(FromDIP(38), FromDIP(24)));
    m_bitmap_timelapse_img->Hide();

    m_bitmap_recording_img = new wxStaticBitmap(m_panel_monitoring_title, wxID_ANY, wxNullBitmap, wxDefaultPosition, wxSize(FromDIP(38), FromDIP(24)), 0);
    m_bitmap_recording_img->SetMinSize(wxSize(FromDIP(38), FromDIP(24)));
    m_bitmap_timelapse_img->Hide();

    m_bitmap_vcamera_img = new wxStaticBitmap(m_panel_monitoring_title, wxID_ANY, wxNullBitmap, wxDefaultPosition, wxSize(FromDIP(38), FromDIP(24)), 0);
    m_bitmap_vcamera_img->SetMinSize(wxSize(FromDIP(38), FromDIP(24)));
    m_bitmap_vcamera_img->Hide();

    m_camera_fullscreen_button = new CameraItem(m_panel_monitoring_title, "camera_fullscreen", "camera_fullscreen_hover");
    m_camera_fullscreen_button->SetMinSize(wxSize(FromDIP(38), FromDIP(24)));
    m_camera_fullscreen_button->SetBackgroundColour(STATUS_TITLE_BG);

    //m_setting_button = new CameraItem(m_panel_monitoring_title, "camera_setting", "camera_setting_hover");
    m_setting_button = new DevSettingButton(m_panel_monitoring_title);
    m_setting_button->SetMinSize(wxSize(FromDIP(38), FromDIP(24)));
    m_setting_button->SetBackgroundColour(StateColor::themed_surface_f8(wxGetApp().dark_mode()));

    m_bitmap_sdcard_img->SetToolTip(_L("Storage"));
    m_bitmap_timelapse_img->SetToolTip(_L("Timelapse"));
    m_bitmap_recording_img->SetToolTip(_L("Video"));
    m_bitmap_vcamera_img->SetToolTip(_L("Go Live"));
    m_camera_fullscreen_button->SetToolTip(_L("Enter Camera Full Screen"));
    //m_setting_button->SetToolTip(_L("Camera Setting"));
    m_setting_button->SetToolTip(_L("Printer Setting"));
    //y84
    m_setting_button->Bind(wxEVT_LEFT_UP, [this](wxMouseEvent&) {
        static bool s_setting_dialog_opening = false;
        if (s_setting_dialog_opening)
            return;
        s_setting_dialog_opening = true;
        auto* dlg = new DeviceSettingDialog(wxGetApp().mainframe);
        m_setting_dlg = dlg;
        wxGetApp().CallAfter([this, dlg]() {
            dlg->ShowModal();
            if (m_setting_dlg == dlg)
                m_setting_dlg = nullptr;
            dlg->Destroy();
            s_setting_dialog_opening = false;
        });
    });

    //cj
    m_setting_button->Hide();

    bSizer_monitoring_title->Add(m_bitmap_sdcard_img, 0, wxALIGN_CENTER_VERTICAL | wxALL, FromDIP(5));

    //cj_5 HMS notification button — inserted after visible sdcard button, before hidden items.
    m_hms_btn = new HMSIndicatorButton(m_panel_monitoring_title);
    m_hms_btn->SetToolTip(_L("QDC Notifications"));
    m_hms_btn->set_has_errors(false);
    m_hms_btn->Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent&) {
        //cj_5 Look up machine type for wiki URL
        std::string machine_type;
        if (auto* qdsdev = wxGetApp().qdsdevmanager) {
            if (auto dev = qdsdev->getDevice(m_hms_device_id))
                machine_type = dev->m_type;
        }
        auto* dlg = new HMSDialog(wxGetApp().mainframe, m_hms_items, machine_type);
        m_hms_dlg = dlg;
        dlg->ShowModal();
        m_hms_dlg = nullptr;
        dlg->Destroy();
        //cj_5 Mark all as read after dialog closes.
        clear_hms_unread();
    });

    bSizer_monitoring_title->Add(m_bitmap_timelapse_img, 0, wxALIGN_CENTER_VERTICAL | wxALL, FromDIP(5));
    bSizer_monitoring_title->Add(m_bitmap_recording_img, 0, wxALIGN_CENTER_VERTICAL | wxALL, FromDIP(5));
    bSizer_monitoring_title->Add(m_bitmap_vcamera_img, 0, wxALIGN_CENTER_VERTICAL | wxALL, FromDIP(5));
    bSizer_monitoring_title->Add(m_camera_fullscreen_button, 0, wxALIGN_CENTER_VERTICAL | wxALL, FromDIP(5)); //y81
    bSizer_monitoring_title->Add(m_setting_button, 0, wxALIGN_CENTER_VERTICAL | wxALL, FromDIP(5));

    bSizer_monitoring_title->Add(FromDIP(13), 0, 0);
    bSizer_monitoring_title->Add(m_hms_btn, 0, wxALIGN_CENTER_VERTICAL | wxALL, FromDIP(5));

    m_panel_monitoring_title->SetSizer(bSizer_monitoring_title);
    m_panel_monitoring_title->Layout();
    bSizer_monitoring_title->Fit(m_panel_monitoring_title);
    sizer->Add(m_panel_monitoring_title, 0, wxEXPAND | wxALL, 0);

    //    media_ctrl_panel              = new wxPanel(this, wxID_ANY, wxDefaultPosition, wxDefaultSize);
    //    media_ctrl_panel->SetBackgroundColour(*wxBLACK);
    //    wxBoxSizer *bSizer_monitoring = new wxBoxSizer(wxVERTICAL);

    //y76
    // m_media_ctrl = new wxMediaCtrl3(this);
    // m_media_ctrl->SetMinSize(wxSize(PAGE_MIN_WIDTH, FromDIP(288)));

    VideoPanel* test_panel = new VideoPanel(this);
    m_media_ctrl = test_panel;
	m_media_play_ctrl = new MediaPlayCtrl(this, test_panel, wxDefaultPosition, wxSize(-1, FromDIP(40)));
	
    // test_panel->SetStreamUrl("http://192.168.110.17/webcam/?action=snapshot");
    // test_panel->Play();
// 	if (!m_media_ctrl->Create(this, wxID_ANY))  // Windows: WMP10 recommended
// 	{
// 		wxLogError("Failed to create media control.");
// 	}
// 
//     m_media_ctrl->Load(wxURI("http://2k2m4y94k1bwd4d3mf86.aliyun.qidi3dprinter.com:7680/webcam"));
// 	

	sizer->Add(test_panel, 1, wxEXPAND | wxALL, 0);
    sizer->Add(m_media_play_ctrl, 0, wxEXPAND | wxALL, 0);
    m_camera_media_sizer = sizer;
    //    media_ctrl_panel->SetSizer(bSizer_monitoring);
    //    media_ctrl_panel->Layout();
    //
    //    sizer->Add(media_ctrl_panel, 1, wxEXPAND | wxALL, 1);
    return sizer;
}

wxBoxSizer *StatusBasePanel::create_machine_control_page(wxWindow *parent)
{
    wxBoxSizer *bSizer_right = new wxBoxSizer(wxVERTICAL);

    m_panel_control_title = new wxPanel(parent, wxID_ANY, wxDefaultPosition, wxSize(-1, CONTROL_TITLE_BAR_HEIGHT), wxTAB_TRAVERSAL);
    m_panel_control_title->SetBackgroundColour(StateColor::themed_surface_f8(wxGetApp().dark_mode()));

    wxBoxSizer *bSizer_control_title = new wxBoxSizer(wxHORIZONTAL);
    m_staticText_control             = new Label(m_panel_control_title, _L("Control"));
    m_staticText_control->Wrap(-1);
    // m_staticText_control->SetFont(PAGE_TITLE_FONT);
    m_staticText_control->SetForegroundColour(PAGE_TITLE_FONT_COL);
    m_staticText_control->Hide();

    //cj_1
    wxPanel* m_tabPanel = create_tab_page(m_panel_control_title);
    create_model_fun(m_panel_control_title);
    create_timelapse_fun(m_panel_control_title);

    //y76
	StateColor btn_bg_blue(std::pair<wxColour, int>(AMS_CONTROL_DISABLE_COLOUR, StateColor::Disabled), std::pair<wxColour, int>(wxColour(95, 82, 253), StateColor::Pressed),
		std::pair<wxColour, int>(wxColour(129, 150, 255), StateColor::Hovered), std::pair<wxColour, int>(AMS_CONTROL_BRAND_COLOUR, StateColor::Normal));
	StateColor btn_bd_blue(std::pair<wxColour, int>(AMS_CONTROL_WHITE_COLOUR, StateColor::Disabled), std::pair<wxColour, int>(AMS_CONTROL_BRAND_COLOUR, StateColor::Enabled));

    m_parts_btn = new Button(m_panel_control_title, _L("Printer Parts"));
    m_parts_btn->SetBackgroundColor(btn_bg_blue);
    m_parts_btn->SetBorderColor(btn_bd_blue);
    m_parts_btn->SetTextColor(wxColour("#FFFFFE"));
    m_parts_btn->SetSize(wxSize(FromDIP(128), FromDIP(26)));
    m_parts_btn->SetMinSize(wxSize(-1, FromDIP(26)));

    m_options_btn = new Button(m_panel_control_title, _L("Print Options"));
    m_options_btn->SetBackgroundColor(btn_bg_blue);
    m_options_btn->SetBorderColor(btn_bd_blue);
    m_options_btn->SetTextColor(wxColour("#FFFFFE"));
    m_options_btn->SetSize(wxSize(FromDIP(128), FromDIP(26)));
    m_options_btn->SetMinSize(wxSize(-1, FromDIP(26)));

    m_safety_btn = new Button(m_panel_control_title, _L("Safety Options"));
    m_safety_btn->SetBackgroundColor(btn_bg_blue);
    m_safety_btn->SetBorderColor(btn_bd_blue);
    m_safety_btn->SetTextColor(wxColour("#FFFFFE"));
    m_safety_btn->SetSize(wxSize(FromDIP(128), FromDIP(26)));
    m_safety_btn->SetMinSize(wxSize(-1, FromDIP(26)));

    m_calibration_btn = new Button(m_panel_control_title, _L("Calibration"));
    m_calibration_btn->SetBackgroundColor(btn_bg_blue);
    m_calibration_btn->SetBorderColor(btn_bd_blue);
    m_calibration_btn->SetTextColor(wxColour("#FFFFFE"));
    m_calibration_btn->SetSize(wxSize(FromDIP(128), FromDIP(26)));
    m_calibration_btn->SetMinSize(wxSize(-1, FromDIP(26)));
    m_calibration_btn->EnableTooltipEvenDisabled();
    m_calibration_btn->Hide();
    m_options_btn->Hide();
    m_safety_btn->Hide();

	bSizer_control_title->Add(m_staticText_control, 1, wxALIGN_CENTER_VERTICAL | wxLEFT, PAGE_TITLE_LEFT_MARGIN);
	bSizer_control_title->Add(m_tabPanel, 1, wxALL, FromDIP(3));
    bSizer_control_title->Add(40, 10, 0, wxEXPAND, 0);
	bSizer_control_title->Add(m_model_button_panel, 0, wxALL, FromDIP(5));
    bSizer_control_title->Add(m_timelapse_button_panel, 0, wxALL, FromDIP(5));
    m_timelapse_button_panel->Hide();
// 
//     bSizer_control_title->Add(m_parts_btn, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(10));
//     bSizer_control_title->Add(m_options_btn, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(10));
//     bSizer_control_title->Add(m_safety_btn, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(10));
//     bSizer_control_title->Add(m_calibration_btn, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(10));

    m_panel_control_title->SetSizer(bSizer_control_title);
    m_panel_control_title->Layout();
    bSizer_right->Add(m_panel_control_title,0, wxEXPAND | wxALL, 0);

	//cj_2
	m_control_panel = new wxPanel(parent);
    wxBoxSizer *bSizer_control = new wxBoxSizer(wxVERTICAL);
	m_control_panel->SetSizer(bSizer_control);

    auto temp_axis_ctrl_sizer  = create_temp_axis_group(m_control_panel);
    auto m_filament_load_sizer = create_filament_group(m_control_panel);

    /* ams or rack*/
    wxSizer *ams_rack_sizer = new wxBoxSizer(wxHORIZONTAL);
    ams_rack_sizer->Add(create_ams_group(m_control_panel), 0, wxEXPAND | wxLEFT);

    m_panel_nozzle_rack = new wgtDeviceNozzleRack(m_control_panel);
    m_panel_nozzle_rack->Show(false);
    ams_rack_sizer->Add(m_panel_nozzle_rack, 0, wxEXPAND | wxLEFT);

    m_ams_rack_switch = new SwitchBoard(m_control_panel, _L("Filament"), _L("Hotends"), wxSize(FromDIP(126), FromDIP(26)));
    m_ams_rack_switch->updateState("left");
    m_ams_rack_switch->Hide();
    m_ams_rack_switch->Bind(wxCUSTOMEVT_SWITCH_POS, &StatusBasePanel::on_ams_rack_switch, this);

    bSizer_control->Add(0, 0, 0, wxTOP, FromDIP(4));
    bSizer_control->Add(temp_axis_ctrl_sizer, 0, wxALIGN_CENTER | wxLEFT | wxRIGHT, FromDIP(8));
    bSizer_control->Add(m_ams_rack_switch, 0, wxALIGN_CENTRE | wxTOP, FromDIP(6));
    bSizer_control->Add(0, 0, 0, wxTOP, FromDIP(6));
    bSizer_control->Add(ams_rack_sizer, 0, wxALIGN_CENTER | wxLEFT | wxRIGHT, FromDIP(8));
    bSizer_control->Add(0, 0, 0, wxTOP, FromDIP(6));
    bSizer_control->Add(m_filament_load_sizer, 0, wxALIGN_CENTER | wxLEFT | wxRIGHT, FromDIP(8));
    bSizer_control->Add(0, 0, 0, wxTOP, FromDIP(4));

    
	//cj_3
    m_model_panel = new ModelFileListView(parent, this);
    //cj_4
    m_timelapse_host = new TimelapsePanelHost(parent, this);

	bSizer_right->Add(m_control_panel, 0, wxEXPAND | wxALL, 0);
	bSizer_right->Add(m_model_panel, 0, wxEXPAND | wxALL, 0);
	bSizer_right->Add(m_timelapse_host, 0, wxEXPAND | wxALL, 0);

    m_model_panel->sync_file_list_surface_colours();
    m_timelapse_host->GetFileList()->sync_file_list_surface_colours();
    m_timelapse_host->Hide();
    m_timelapse_host->GetFileList()->Bind(wxEVT_CHECKBOX, &StatusBasePanel::on_timelapse_checkchange, this);
    return bSizer_right;
}

//cj_2
wxPanel* StatusBasePanel::create_tab_page(wxWindow* parent)
{

    StateColor add_btn_bg(
        std::pair<wxColour, int>(wxColour(0, 66, 255), StateColor::Pressed),
        //std::pair<wxColour, int>(wxColour(238, 238, 238), StateColor::NotHovered),
        std::pair<wxColour, int>(wxColour(116, 168, 255), StateColor::Hovered),
        std::pair<wxColour, int>(wxColour(238, 238, 238), StateColor::Normal)
    );

	StateColor btn_text_color(std::pair<wxColour, int>(wxColour(153, 153, 153), StateColor::Normal)
        
		);

    auto setButtonTri = [add_btn_bg, btn_text_color](Button* button) {
        if (button == nullptr) {
            return;
        }
        button->SetBackgroundColor(add_btn_bg);
        button->SetBorderWidth(0);
        button->SetFont(Label::Body_15);
        button->SetMinSize(wxSize(button->FromDIP(CONTROL_TAB_BTN_WIDTH_DIP), button->FromDIP(CONTROL_TAB_BTN_HEIGHT_DIP)));
        button->SetTextColor(btn_text_color);
        button->SetCanFocus(false);

        button->SetBackgroundColour(wxColour(238, 238, 238));

    };

	wxPanel* tab = new wxPanel(parent);
    wxBoxSizer* tabSizer = new wxBoxSizer(wxHORIZONTAL);
    tab->SetSizer(tabSizer);{
        m_control_tab = new Button(tab, _L("Control"));
        setButtonTri(m_control_tab);

        m_model_tab = new Button(tab, _L("Model"));
        setButtonTri(m_model_tab);

        m_timelapse_tab = new Button(tab, _L("Timelapse"));
        setButtonTri(m_timelapse_tab);
    }
    tabSizer->Add(m_control_tab, 0, wxALIGN_CENTER | wxLEFT | wxRIGHT, FromDIP(0));
    tabSizer->Add(m_model_tab, 0, wxALIGN_CENTER | wxLEFT | wxRIGHT, FromDIP(0));
    tabSizer->Add(m_timelapse_tab, 0, wxALIGN_CENTER | wxLEFT | wxRIGHT, FromDIP(0));
    
    
    tab->SetBackgroundColour(StateColor::themed_surface_f8(wxGetApp().dark_mode()));
    

	m_control_tab->Bind(wxEVT_BUTTON, &StatusBasePanel::on_control_tab, this);
    m_model_tab->Bind(wxEVT_BUTTON, &StatusBasePanel::on_model_tab, this);
    m_timelapse_tab->Bind(wxEVT_BUTTON, &StatusBasePanel::on_timelapse_tab, this);

    return tab;
}

//cj_2
wxPanel* StatusBasePanel::create_model_fun(wxWindow* parent)
{
    const wxColour k_tool_blue(68, 121, 251);

    m_model_button_panel = new wxPanel(parent);
    wxBoxSizer* sizer = new wxBoxSizer(wxHORIZONTAL);
    m_model_button_panel->SetSizer(sizer);

    const int icon_px_refresh = m_model_button_panel->FromDIP(16);
    const int btn_side = m_model_button_panel->FromDIP(28);
    const wxSize btn_sz(btn_side, btn_side);
    const int corner = m_model_button_panel->FromDIP(MONITOR_FILE_LIST_TOOL_BTN_CORNER_DIP);
    auto make_tool = [&](const char* bmp, bool always_blue, int icon_px_override = 0) -> RoundedToolButton* {
        const int ipx = icon_px_override > 0 ? icon_px_override : m_model_button_panel->FromDIP(16);
        RoundedToolButton* b = new RoundedToolButton(m_model_button_panel,
            create_scaled_bitmap(bmp, m_model_button_panel, ipx), btn_sz, corner);
        if (always_blue) {
            b->SetToolBg(k_tool_blue);
            b->Enable(true);
        }
        b->SetCanFocus(false);
        return b;
    };

    m_model_flash_btn = make_tool("file_flash", true, icon_px_refresh);
    m_model_flash_btn->SetToolTip(_L("Refresh"));
    m_model_flash_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { request_refresh_file_lists(); });

    const int gap = m_model_button_panel->FromDIP(14);
    sizer->Add(m_model_flash_btn, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, FromDIP(12));
    m_model_button_panel->SetBackgroundColour(StateColor::themed_surface_f8(wxGetApp().dark_mode()));

    return m_model_button_panel;
}

//cj_3
wxPanel* StatusBasePanel::create_timelapse_fun(wxWindow* parent)
{
    const wxColour k_tool_blue(68, 121, 251);
    const wxColour k_tool_disabled(196, 196, 196);

    m_timelapse_button_panel = new wxPanel(parent);
    wxBoxSizer* sizer = new wxBoxSizer(wxHORIZONTAL);
    m_timelapse_button_panel->SetSizer(sizer);

    const int icon_px = m_timelapse_button_panel->FromDIP(16);
    const int icon_px_refresh = m_timelapse_button_panel->FromDIP(16);
    const int icon_px_delete = m_timelapse_button_panel->FromDIP(18);
    const int btn_side = m_timelapse_button_panel->FromDIP(28);
    const wxSize btn_sz(btn_side, btn_side);
    const int corner = m_timelapse_button_panel->FromDIP(MONITOR_FILE_LIST_TOOL_BTN_CORNER_DIP);
    auto make_tool = [&](const char* bmp, bool always_blue, int icon_px_override = 0) -> RoundedToolButton* {
        const int ipx = icon_px_override > 0 ? icon_px_override : icon_px;
        RoundedToolButton* b = new RoundedToolButton(m_timelapse_button_panel,
            create_scaled_bitmap(bmp, m_timelapse_button_panel, ipx), btn_sz, corner);
        if (always_blue) {
            b->SetToolBg(k_tool_blue);
            b->Enable(true);
        } else {
            b->SetToolBg(k_tool_disabled);
            b->Enable(false);
        }
        b->SetCanFocus(false);
        return b;
    };

    m_timelapse_flash_btn = make_tool("file_flash", true, icon_px_refresh);
    m_timelapse_flash_btn->SetToolTip(_L("Refresh"));
    m_timelapse_flash_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { request_refresh_file_lists(); });

    m_timelapse_delete_btn = make_tool("file_delete", false, icon_px_delete);
    m_timelapse_delete_btn->SetToolTip(_L("Delete"));
    //cj_4
    m_timelapse_delete_btn->Hide();

    const int gap = m_timelapse_button_panel->FromDIP(14);
    sizer->Add(m_timelapse_flash_btn, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, FromDIP(12));
    sizer->Add(m_timelapse_delete_btn, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, gap);
    m_timelapse_button_panel->SetBackgroundColour(StateColor::themed_surface_f8(wxGetApp().dark_mode()));
    return m_timelapse_button_panel;
}

void StatusBasePanel::open_monitor_download_folder(wxCommandEvent&)
{
    std::string download_path = wxGetApp().app_config->get("download_path");
    if (download_path.empty()) {
        show_monitor_download_notice(GetParent(), _L("Open download folder"),
            _L("Please set the download path in Preferences first."));
        return;
    }
    boost::filesystem::create_directories(boost::filesystem::path(download_path));
    desktop_open_folder(download_path);
}

wxBoxSizer *StatusBasePanel::create_temp_axis_group(wxWindow *parent)
{
    auto sizer = new wxBoxSizer(wxVERTICAL);
    auto box   = new StaticBox(parent);
    StateColor box_colour(std::pair<wxColour, int>(*wxWHITE, StateColor::Normal));
    StateColor box_border_colour(std::pair<wxColour, int>(STATUS_PANEL_BG, StateColor::Normal));

    box->SetBackgroundColor(box_colour);
    box->SetBorderColor(box_border_colour);
    box->SetBackgroundColour(wxColour(255, 255, 255));
    box->SetCornerRadius(5);
    box->SetMinSize(wxSize(FromDIP(586), -1));
    box->SetMaxSize(wxSize(FromDIP(586), -1));

    wxBoxSizer *content_sizer = new wxBoxSizer(wxHORIZONTAL);
    wxBoxSizer *m_temp_ctrl   = create_temp_control(box);

    m_temp_temp_line = new wxPanel(box);
    m_temp_temp_line->SetMaxSize(wxSize(FromDIP(1), -1));
    m_temp_temp_line->SetMinSize(wxSize(FromDIP(1), -1));
    m_temp_temp_line->SetBackgroundColour(STATIC_BOX_LINE_COL);

    auto m_axis_sizer = create_axis_control(box);
    auto bedPanel     = create_bed_control(box);

    wxBoxSizer *extruder_sizer             = create_extruder_control(box);
    wxBoxSizer *axis_and_bed_control_sizer = new wxBoxSizer(wxVERTICAL);
    axis_and_bed_control_sizer->Add(m_axis_sizer, 0, wxEXPAND | wxALL, 0);
    axis_and_bed_control_sizer->Add(bedPanel, 0, wxALIGN_CENTER, 0);

    content_sizer->Add(m_temp_ctrl, 0, wxEXPAND | wxALL, FromDIP(5));
    content_sizer->Add(m_temp_temp_line, 0, wxEXPAND, 1);
    content_sizer->Add(axis_and_bed_control_sizer, 1, wxALIGN_CENTER, 0);

    m_temp_extruder_line = new wxPanel(box);
    m_temp_extruder_line->SetMaxSize(wxSize(FromDIP(1), -1));
    m_temp_extruder_line->SetMinSize(wxSize(FromDIP(1), -1));
    m_temp_extruder_line->SetBackgroundColour(STATIC_BOX_LINE_COL);

    content_sizer->Add(m_temp_extruder_line, 0, wxEXPAND, 1);
    content_sizer->Add(extruder_sizer, 0, wxEXPAND | wxTOP | wxBOTTOM, FromDIP(12));
    content_sizer->Add(0, 0, 0, wxRIGHT, FromDIP(3));

    box->SetSizer(content_sizer);
    sizer->Add(box, 0, wxEXPAND | wxALL, FromDIP(0));
    return sizer;
}

wxBoxSizer *StatusBasePanel::create_temp_control(wxWindow *parent)
{
    auto sizer = new wxBoxSizer(wxVERTICAL);

    wxWindowID nozzle_id = wxWindow::NewControlId();
    m_tempCtrl_nozzle    = new TempInput(parent, nozzle_id, TEMP_BLANK_STR, TempInputType::TEMP_OF_NORMAL_TYPE, TEMP_BLANK_STR, wxString("monitor_nozzle_temp"),
                                         wxString("monitor_nozzle_temp_active"), wxDefaultPosition, wxDefaultSize, wxALIGN_CENTER);
    m_tempCtrl_nozzle->SetMinSize(TEMP_CTRL_MIN_SIZE_ALIGN_TWO_ICON);
    m_tempCtrl_nozzle->AddTemp(0); // zero is default temp
    m_tempCtrl_nozzle->SetMinTemp(20);
    m_tempCtrl_nozzle->SetMaxTemp(300);
    m_tempCtrl_nozzle->SetBorderWidth(FromDIP(2));

    StateColor tempinput_text_colour(std::make_pair(DISCONNECT_TEXT_COL, (int) StateColor::Disabled), std::make_pair(NORMAL_TEXT_COL, (int) StateColor::Normal));
    StateColor tempinput_border_colour(std::make_pair(*wxWHITE, (int) StateColor::Disabled), std::make_pair(BUTTON_HOVER_COL, (int) StateColor::Focused),
                                       std::make_pair(BUTTON_HOVER_COL, (int) StateColor::Hovered), std::make_pair(*wxWHITE, (int) StateColor::Normal));

    m_tempCtrl_nozzle->SetTextColor(tempinput_text_colour);
    m_tempCtrl_nozzle->SetBorderColor(tempinput_border_colour);

    m_tempCtrl_nozzle_deputy = new TempInput(parent, nozzle_id, TEMP_BLANK_STR, TempInputType::TEMP_OF_NORMAL_TYPE, TEMP_BLANK_STR, wxString("monitor_nozzle_temp"),
                                             wxString("monitor_nozzle_temp_active"), wxDefaultPosition, wxDefaultSize, wxALIGN_CENTER);
    m_tempCtrl_nozzle_deputy->SetMinSize(TEMP_CTRL_MIN_SIZE_ALIGN_TWO_ICON);
    m_tempCtrl_nozzle_deputy->AddTemp(0); // zero is default temp
    m_tempCtrl_nozzle_deputy->SetMinTemp(20);
    m_tempCtrl_nozzle_deputy->SetMaxTemp(300);
    m_tempCtrl_nozzle_deputy->SetBorderWidth(FromDIP(2));

    m_tempCtrl_nozzle_deputy->SetTextColor(tempinput_text_colour);
    m_tempCtrl_nozzle_deputy->SetBorderColor(tempinput_border_colour);

    sizer->Add(m_tempCtrl_nozzle_deputy, 0, wxEXPAND | wxALL, 1);
    sizer->Add(m_tempCtrl_nozzle, 0, wxEXPAND | wxALL, 1);
    m_tempCtrl_nozzle_deputy->Hide();

    m_line_nozzle = new StaticLine(parent);
    m_line_nozzle->SetLineColour(STATIC_BOX_LINE_COL);
    m_line_nozzle->SetSize(wxSize(FromDIP(1), -1));
    sizer->Add(m_line_nozzle, 0, wxEXPAND | wxLEFT | wxRIGHT, 12);

    wxWindowID bed_id = wxWindow::NewControlId();
    m_tempCtrl_bed    = new TempInput(parent, bed_id, TEMP_BLANK_STR, TempInputType::TEMP_OF_NORMAL_TYPE, TEMP_BLANK_STR, wxString("monitor_bed_temp"),
                                      wxString("monitor_bed_temp_active"), wxDefaultPosition, wxDefaultSize, wxALIGN_CENTER);
    m_tempCtrl_bed->AddTemp(0); // zero is default temp
    m_tempCtrl_bed->SetMinTemp(bed_temp_range[0]);
    m_tempCtrl_bed->SetMaxTemp(bed_temp_range[1]);
    m_tempCtrl_bed->SetMinSize(TEMP_CTRL_MIN_SIZE_ALIGN_ONE_ICON);
    m_tempCtrl_bed->SetBorderWidth(FromDIP(2));
    m_tempCtrl_bed->SetTextColor(tempinput_text_colour);
    m_tempCtrl_bed->SetBorderColor(tempinput_border_colour);
    sizer->Add(m_tempCtrl_bed, 0, wxEXPAND | wxALL, 1);

    auto line = new StaticLine(parent);
    line->SetLineColour(STATIC_BOX_LINE_COL);
    sizer->Add(line, 0, wxEXPAND | wxLEFT | wxRIGHT, 12);

    wxWindowID frame_id = wxWindow::NewControlId();
    m_tempCtrl_chamber  = new TempInput(parent, frame_id, TEMP_BLANK_STR, TempInputType::TEMP_OF_NORMAL_TYPE, TEMP_BLANK_STR, wxString("monitor_frame_temp"),
                                        wxString("monitor_frame_temp_active"), wxDefaultPosition, wxDefaultSize, wxALIGN_CENTER);
    m_tempCtrl_chamber->AddTemp(0); // zero is default temp
    m_tempCtrl_chamber->SetReadOnly(true);
    m_tempCtrl_chamber->SetMinTemp(default_champer_temp_min);
    m_tempCtrl_chamber->SetMaxTemp(default_champer_temp_max);
    m_tempCtrl_chamber->SetMinSize(TEMP_CTRL_MIN_SIZE_ALIGN_ONE_ICON);
    m_tempCtrl_chamber->SetBorderWidth(FromDIP(2));
    m_tempCtrl_chamber->SetTextColor(tempinput_text_colour);
    m_tempCtrl_chamber->SetBorderColor(tempinput_border_colour);
    sizer->Add(m_tempCtrl_chamber, 0, wxEXPAND | wxALL, 1);

    m_misc_ctrl_sizer = create_misc_control(parent);
    sizer->Add(m_misc_ctrl_sizer, 0, wxEXPAND, 0);
    return sizer;
}

wxBoxSizer *StatusBasePanel::create_misc_control(wxWindow *parent)
{
    wxBoxSizer *sizer = new wxBoxSizer(wxVERTICAL);

    wxBoxSizer *line_sizer = new wxBoxSizer(wxHORIZONTAL);

    /* create speed control */
    m_switch_speed = new ImageSwitchButton(parent, m_bitmap_speed_active, m_bitmap_speed);
    m_switch_speed->SetLabels(_L("100%"), _L("100%"));
    m_switch_speed->SetMinSize(MISC_BUTTON_2FAN_SIZE);
    m_switch_speed->SetMaxSize(MISC_BUTTON_2FAN_SIZE);
    m_switch_speed->SetPadding(FromDIP(3));
    m_switch_speed->SetBorderWidth(FromDIP(2));
    m_switch_speed->SetFont(Label::Head_13);
    m_switch_speed->SetTextColor(StateColor(std::make_pair(DISCONNECT_TEXT_COL, (int) StateColor::Disabled), std::make_pair(NORMAL_TEXT_COL, (int) StateColor::Normal)));
    m_switch_speed->SetValue(false);
    line_sizer->Add(m_switch_speed, 1, wxALIGN_CENTER | wxALL, 0);

    auto line = new StaticLine(parent, true);
    line->SetLineColour(STATIC_BOX_LINE_COL);
    line_sizer->Add(line, 0, wxEXPAND | wxTOP | wxBOTTOM, 4);

    /* create lamp control */
    m_switch_lamp = new ImageSwitchButton(parent, m_bitmap_lamp_on, m_bitmap_lamp_off);
    m_switch_lamp->SetLabels(_L("Lamp"), _L("Lamp"));
    m_switch_lamp->SetMinSize(MISC_BUTTON_2FAN_SIZE);
    m_switch_lamp->SetMaxSize(MISC_BUTTON_2FAN_SIZE);
    m_switch_lamp->SetPadding(FromDIP(3));
    m_switch_lamp->SetBorderWidth(FromDIP(2));
    m_switch_lamp->SetFont(Label::Head_13);
    m_switch_lamp->SetTextColor(StateColor(std::make_pair(DISCONNECT_TEXT_COL, (int) StateColor::Disabled), std::make_pair(NORMAL_TEXT_COL, (int) StateColor::Normal)));
    line_sizer->Add(m_switch_lamp, 1, wxALIGN_CENTER | wxALL, 0);

    // sizer->Add(line_sizer, 0, wxEXPAND, FromDIP(5));
    line = new StaticLine(parent);
    line->SetLineColour(STATIC_BOX_LINE_COL);
    sizer->Add(line, 0, wxEXPAND | wxLEFT | wxRIGHT, 12);

    m_fan_panel = new StaticBox(parent);
    m_fan_panel->SetMinSize(MISC_BUTTON_PANEL_SIZE);
    m_fan_panel->SetMaxSize(MISC_BUTTON_PANEL_SIZE);
    m_fan_panel->SetBackgroundColor(*wxWHITE);
    m_fan_panel->SetBorderWidth(0);
    m_fan_panel->SetCornerRadius(0);

    auto fan_line_sizer = new wxBoxSizer(wxHORIZONTAL);
    m_switch_fan        = new FanSwitchButton(m_fan_panel, m_bitmap_fan_on, m_bitmap_fan_off);
    m_switch_fan->SetValue(false);
    m_switch_fan->SetMinSize(MISC_BUTTON_1FAN_SIZE);
    m_switch_fan->SetMaxSize(MISC_BUTTON_1FAN_SIZE);
    m_switch_fan->SetPadding(FromDIP(1));
    m_switch_fan->SetBorderWidth(0);
    m_switch_fan->SetCornerRadius(0);
    m_switch_fan->SetFont(::Label::Body_10);
    m_switch_fan->UseTextFan();
    m_switch_fan->SetTextColor(StateColor(std::make_pair(DISCONNECT_TEXT_COL, (int) StateColor::Disabled), std::make_pair(NORMAL_FAN_TEXT_COL, (int) StateColor::Normal)));

    m_switch_fan->Bind(wxEVT_ENTER_WINDOW, [this](auto &e) { m_fan_panel->SetBackgroundColor(wxColour(68, 121, 251)); });

    m_switch_fan->Bind(wxEVT_LEAVE_WINDOW, [this, parent](auto &e) { m_fan_panel->SetBackgroundColor(parent->GetBackgroundColour()); });

    fan_line_sizer->Add(m_switch_fan, 1, wxEXPAND | wxALL, FromDIP(2));

    m_fan_panel->SetSizer(fan_line_sizer);
    m_fan_panel->Layout();
    m_fan_panel->Fit();
    sizer->Add(m_fan_panel, 0, wxEXPAND, FromDIP(5));
    line = new StaticLine(parent);
    line->SetLineColour(STATIC_BOX_LINE_COL);
    sizer->Add(line, 0, wxEXPAND | wxLEFT | wxRIGHT, 12);

    sizer->Add(line_sizer, 0, wxEXPAND, FromDIP(5));
    return sizer;
}

void StatusBasePanel::reset_temp_misc_control()
{
    // reset temp string
    m_tempCtrl_nozzle->SetIconNormal();
    m_tempCtrl_nozzle->SetLabel(TEMP_BLANK_STR);
    m_tempCtrl_nozzle->GetTextCtrl()->SetValue(TEMP_BLANK_STR);

    m_tempCtrl_nozzle_deputy->SetIconNormal();
    m_tempCtrl_nozzle_deputy->SetLabel(TEMP_BLANK_STR);
    m_tempCtrl_nozzle_deputy->GetTextCtrl()->SetValue(TEMP_BLANK_STR);

    m_tempCtrl_bed->SetIconNormal();
    m_tempCtrl_bed->SetLabel(TEMP_BLANK_STR);
    m_tempCtrl_bed->GetTextCtrl()->SetValue(TEMP_BLANK_STR);

    m_tempCtrl_chamber->SetIconNormal();
    m_tempCtrl_chamber->SetLabel(TEMP_BLANK_STR);
    m_tempCtrl_chamber->GetTextCtrl()->SetValue(TEMP_BLANK_STR);

    m_tempCtrl_nozzle->Enable(true);
    m_tempCtrl_nozzle_deputy->Enable(true);
    m_tempCtrl_chamber->Enable(true);
    m_tempCtrl_bed->Enable(true);

    // reset misc control
    m_switch_speed->SetLabels(_L("100%"), _L("100%"));
    m_switch_speed->SetValue(false);
    m_switch_lamp->SetLabels(_L("Lamp"), _L("Lamp"));
    m_switch_lamp->SetValue(false);
    /*m_switch_nozzle_fan->SetValue(false);
    m_switch_printing_fan->SetValue(false);
    m_switch_cham_fan->SetValue(false);*/
}

wxBoxSizer *StatusBasePanel::create_axis_control(wxWindow *parent)
{
    auto sizer = new wxBoxSizer(wxVERTICAL);
    sizer->AddStretchSpacer();
    m_bpButton_xy = new AxisCtrlButton(parent, m_bitmap_axis_home);
    m_bpButton_xy->SetTextColor(StateColor(std::make_pair(DISCONNECT_TEXT_COL, (int) StateColor::Disabled), std::make_pair(NORMAL_TEXT_COL, (int) StateColor::Normal)));
    m_bpButton_xy->SetMinSize(AXIS_MIN_SIZE);
    m_bpButton_xy->SetSize(AXIS_MIN_SIZE);
    sizer->AddStretchSpacer();
    sizer->Add(m_bpButton_xy, 0, wxALIGN_CENTER | wxALL, 0);
    sizer->AddStretchSpacer();
    return sizer;
}

wxPanel *StatusBasePanel::create_bed_control(wxWindow *parent)
{
    wxBoxSizer *bSizer_z_ctrl = new wxBoxSizer(wxHORIZONTAL);
    auto        panel         = new wxPanel(parent, wxID_ANY);
    panel->SetBackgroundColour(*wxWHITE);

    StateColor z_10_ctrl_bg(std::pair<wxColour, int>(BUTTON_PRESS_COL, StateColor::Pressed), std::pair<wxColour, int>(BUTTON_NORMAL1_COL, StateColor::Normal));
    StateColor z_10_ctrl_bd(std::pair<wxColour, int>(BUTTON_HOVER_COL, StateColor::Hovered), std::pair<wxColour, int>(BUTTON_NORMAL1_COL, StateColor::Normal));

    StateColor z_1_ctrl_bg(std::pair<wxColour, int>(BUTTON_PRESS_COL, StateColor::Pressed), std::pair<wxColour, int>(BUTTON_NORMAL2_COL, StateColor::Normal));
    StateColor z_1_ctrl_bd(std::pair<wxColour, int>(BUTTON_HOVER_COL, StateColor::Hovered), std::pair<wxColour, int>(BUTTON_NORMAL2_COL, StateColor::Normal));

    m_bpButton_z_10 = new Button(panel, wxString("10"), "monitor_bed_up", 0, FromDIP(15));
    m_bpButton_z_10->SetFont(::Label::Body_12);
    m_bpButton_z_10->SetBorderWidth(0);
    m_bpButton_z_10->SetBackgroundColor(z_10_ctrl_bg);
    m_bpButton_z_10->SetBorderColor(z_10_ctrl_bd);
    m_bpButton_z_10->SetTextColor(StateColor(std::make_pair(DISCONNECT_TEXT_COL, (int) StateColor::Disabled), std::make_pair(NORMAL_TEXT_COL, (int) StateColor::Normal)));
    m_bpButton_z_10->SetMinSize(Z_BUTTON_SIZE);
    m_bpButton_z_10->SetSize(Z_BUTTON_SIZE);
    m_bpButton_z_10->SetCornerRadius(0);
    m_bpButton_z_1 = new Button(panel, wxString(" 1"), "monitor_bed_up", 0, FromDIP(15));
    m_bpButton_z_1->SetFont(::Label::Body_12);
    m_bpButton_z_1->SetBorderWidth(0);
    m_bpButton_z_1->SetBackgroundColor(z_1_ctrl_bg);
    m_bpButton_z_1->SetBorderColor(z_1_ctrl_bd);
    m_bpButton_z_1->SetMinSize(Z_BUTTON_SIZE);
    m_bpButton_z_1->SetSize(Z_BUTTON_SIZE);
    m_bpButton_z_1->SetTextColor(StateColor(std::make_pair(DISCONNECT_TEXT_COL, (int) StateColor::Disabled), std::make_pair(NORMAL_TEXT_COL, (int) StateColor::Normal)));

    // bSizer_z_ctrl->Add(0, FromDIP(6), 0, wxEXPAND, 0);

    m_staticText_z_tip = new wxStaticText(panel, wxID_ANY, _L("Bed"), wxDefaultPosition, wxDefaultSize, 0);
    m_staticText_z_tip->SetFont(::Label::Body_12);
    if (wxGetApp().app_config->get("language") == "de_DE") m_staticText_z_tip->SetFont(::Label::Body_11);
    m_staticText_z_tip->Wrap(-1);
    m_staticText_z_tip->SetForegroundColour(TEXT_LIGHT_FONT_COL);
    m_bpButton_z_down_1 = new Button(panel, wxString(" 1"), "monitor_bed_down", 0, FromDIP(15));
    m_bpButton_z_down_1->SetFont(::Label::Body_12);
    m_bpButton_z_down_1->SetBorderWidth(0);
    m_bpButton_z_down_1->SetBackgroundColor(z_1_ctrl_bg);
    m_bpButton_z_down_1->SetBorderColor(z_1_ctrl_bd);
    m_bpButton_z_down_1->SetMinSize(Z_BUTTON_SIZE);
    m_bpButton_z_down_1->SetSize(Z_BUTTON_SIZE);
    m_bpButton_z_down_1->SetTextColor(StateColor(std::make_pair(DISCONNECT_TEXT_COL, (int) StateColor::Disabled), std::make_pair(NORMAL_TEXT_COL, (int) StateColor::Normal)));

    m_bpButton_z_down_10 = new Button(panel, wxString("10"), "monitor_bed_down", 0, FromDIP(15));
    m_bpButton_z_down_10->SetFont(::Label::Body_12);
    m_bpButton_z_down_10->SetBorderWidth(0);
    m_bpButton_z_down_10->SetBackgroundColor(z_10_ctrl_bg);
    m_bpButton_z_down_10->SetBorderColor(z_10_ctrl_bd);
    m_bpButton_z_down_10->SetMinSize(Z_BUTTON_SIZE);
    m_bpButton_z_down_10->SetSize(Z_BUTTON_SIZE);
    m_bpButton_z_down_10->SetTextColor(StateColor(std::make_pair(DISCONNECT_TEXT_COL, (int) StateColor::Disabled), std::make_pair(NORMAL_TEXT_COL, (int) StateColor::Normal)));

    bSizer_z_ctrl->Add(m_bpButton_z_10, 0, wxEXPAND | wxLEFT | wxRIGHT, 0);
    bSizer_z_ctrl->Add(m_bpButton_z_1, 0, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(2));
    bSizer_z_ctrl->Add(m_staticText_z_tip, 0, wxALIGN_CENTRE, FromDIP(5));
    bSizer_z_ctrl->Add(m_bpButton_z_down_1, 0, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(2));
    bSizer_z_ctrl->Add(m_bpButton_z_down_10, 0, wxEXPAND | wxLEFT | wxRIGHT, 0);

    panel->SetSizer(bSizer_z_ctrl);
    panel->Layout();
    panel->Fit();

    return panel;
}

wxBoxSizer *StatusBasePanel::create_extruder_control(wxWindow *parent)
{
    wxBoxSizer *sizer         = new wxBoxSizer(wxVERTICAL);
    wxBoxSizer *bSizer_e_ctrl = new wxBoxSizer(wxVERTICAL);
    auto        panel         = new wxPanel(parent, wxID_ANY);

    panel->SetBackgroundColour(*wxWHITE);
    panel->SetSize(wxSize(FromDIP(143), -1));
    panel->SetMinSize(wxSize(FromDIP(143), -1));
    panel->SetMaxSize(wxSize(FromDIP(143), -1));

    StateColor e_ctrl_bg(std::pair<wxColour, int>(BUTTON_PRESS_COL, StateColor::Pressed), std::pair<wxColour, int>(BUTTON_NORMAL1_COL, StateColor::Normal));
    StateColor e_ctrl_bd(std::pair<wxColour, int>(BUTTON_HOVER_COL, StateColor::Hovered), std::pair<wxColour, int>(BUTTON_NORMAL1_COL, StateColor::Normal));

    m_nozzle_btn_panel = new SwitchBoard(panel, _L("Left"), _L("Right"), wxSize(FromDIP(126), FromDIP(26)));
    m_nozzle_btn_panel->SetAutoDisableWhenSwitch();
    m_nozzle_btn_panel->Hide();
    m_bpButton_e_10 = new Button(panel, "", "monitor_extruder_up", 0, FromDIP(10));
    m_bpButton_e_10->SetBorderWidth(2);
    m_bpButton_e_10->SetBackgroundColor(e_ctrl_bg);
    m_bpButton_e_10->SetBorderColor(e_ctrl_bd);
    m_bpButton_e_10->SetMinSize(wxSize(FromDIP(40), FromDIP(40)));

    m_extruder_book = new wxSimplebook(panel, wxID_ANY, wxDefaultPosition, wxSize(FromDIP(45), FromDIP(112)), 0);

    //cj_1
    auto extruder_img = new ExtruderImage(m_extruder_book, wxID_ANY, 1);
    m_extruder_book->InsertPage(0, extruder_img , "");
	m_extruderImage.push_back(extruder_img);

    for (int nozzle_num = 1; nozzle_num <= 2; nozzle_num++) {
        auto extruder_img = new ExtruderImage(m_extruder_book, wxID_ANY, nozzle_num);
        m_extruder_book->InsertPage(nozzle_num, extruder_img, "");
        m_extruderImage.push_back(extruder_img);
    }
    m_extruder_book->SetSelection(0);

    m_bpButton_e_down_10 = new Button(panel, "", "monitor_extruder_down", 0, FromDIP(10));
    m_bpButton_e_down_10->SetBorderWidth(2);
    m_bpButton_e_down_10->SetBackgroundColor(e_ctrl_bg);
    m_bpButton_e_down_10->SetBorderColor(e_ctrl_bd);
    m_bpButton_e_down_10->SetMinSize(wxSize(FromDIP(40), FromDIP(40)));

    m_extruder_switching_status = new ExtruderSwithingStatus(panel);
    m_extruder_switching_status->SetForegroundColour(TEXT_LIGHT_FONT_COL);
    m_extruder_switching_status->Hide();
    m_extruder_label = new ::Label(panel, _L("Extruder"));
    m_extruder_label->SetFont(::Label::Body_13);
    m_extruder_label->SetForegroundColour(TEXT_LIGHT_FONT_COL);

    bSizer_e_ctrl->Add(0, 0, 0, wxTOP, FromDIP(15));
    bSizer_e_ctrl->Add(m_nozzle_btn_panel, 0, wxALIGN_CENTER_HORIZONTAL, 0);
    bSizer_e_ctrl->Add(0, 0, 0, wxTOP, FromDIP(15));
    bSizer_e_ctrl->Add(m_bpButton_e_10, 0, wxALIGN_CENTER_HORIZONTAL, 0);
    bSizer_e_ctrl->Add(0, 0, 0, wxTOP, FromDIP(7));
    bSizer_e_ctrl->Add(m_extruder_book, 0, wxALIGN_CENTER_HORIZONTAL, 0);
    bSizer_e_ctrl->Add(0, 0, 0, wxTOP, FromDIP(7));
    bSizer_e_ctrl->Add(m_bpButton_e_down_10, 0, wxALIGN_CENTER_HORIZONTAL, 0);
    bSizer_e_ctrl->Add(0, 0, 1, wxEXPAND, 0);
    bSizer_e_ctrl->Add(m_extruder_switching_status, 0, wxALIGN_CENTER_HORIZONTAL, 0);
    bSizer_e_ctrl->Add(m_extruder_label, 0, wxTOP | wxALIGN_CENTER_HORIZONTAL, FromDIP(10));

    panel->SetSizer(bSizer_e_ctrl);
    panel->Layout();
    sizer->Add(panel, 1, wxEXPAND, 0);
    return sizer;
}

StaticBox *StatusBasePanel::create_ams_group(wxWindow *parent)
{
    StateColor box_colour(std::pair<wxColour, int>(*wxWHITE, StateColor::Normal));
    StateColor box_border_colour(std::pair<wxColour, int>(STATUS_PANEL_BG, StateColor::Normal));

    m_ams_control_box = new StaticBox(parent);
    m_ams_control_box->SetBackgroundColor(box_colour);
    m_ams_control_box->SetBorderColor(box_border_colour);
    m_ams_control_box->SetCornerRadius(5);

    m_ams_control_box->SetMinSize(wxSize(FromDIP(586), -1));
    m_ams_control_box->SetBackgroundColour(*wxWHITE);

    m_ams_control = new AMSControl(m_ams_control_box, wxID_ANY);
    m_ams_control->SetDoubleBuffered(true);

    auto sizer_box = new wxBoxSizer(wxVERTICAL);
    sizer_box->Add(m_ams_control, 0, wxALIGN_CENTER_HORIZONTAL | wxALL, FromDIP(3));

    m_ams_control_box->SetBackgroundColour(*wxWHITE);
    m_ams_control_box->SetSizer(sizer_box);
    m_ams_control_box->Layout();
    m_ams_control_box->Fit();
    return m_ams_control_box;
}

wxBoxSizer *StatusBasePanel::create_filament_group(wxWindow *parent)
{
    auto sizer = new wxBoxSizer(wxVERTICAL);

    auto sizer_scale_panel = new wxBoxSizer(wxHORIZONTAL);
    m_scale_panel          = new wxPanel(parent);
    m_scale_panel->SetMinSize(wxSize(FromDIP(586), FromDIP(40)));
    m_scale_panel->SetMaxSize(wxSize(FromDIP(586), FromDIP(40)));
    m_scale_panel->SetBackgroundColour(*wxWHITE);

    auto m_title_filament_loading = new Label(m_scale_panel, _L("Filament loading..."));
    m_title_filament_loading->SetBackgroundColour(*wxWHITE);
    m_title_filament_loading->SetForegroundColour(wxColour(27, 136, 68));
    m_title_filament_loading->SetFont(::Label::Body_14);

    m_img_filament_loading = new wxStaticBitmap(m_scale_panel, wxID_ANY, create_scaled_bitmap("filament_load_fold", this, 24), wxDefaultPosition,
                                                wxSize(FromDIP(24), FromDIP(24)), 0);

    sizer_scale_panel->Add(0, 0, 0, wxLEFT, FromDIP(20));
    sizer_scale_panel->Add(m_title_filament_loading, 0, wxALIGN_CENTER, 0);
    sizer_scale_panel->Add(m_img_filament_loading, 0, wxALIGN_CENTER, 0);
    m_scale_panel->SetSizer(sizer_scale_panel);
    m_scale_panel->Layout();
    m_scale_panel->Fit();
    m_scale_panel->Hide();

    m_title_filament_loading->Bind(wxEVT_LEFT_DOWN, &StatusBasePanel::expand_filament_loading, this);
    m_scale_panel->Bind(wxEVT_LEFT_DOWN, &StatusBasePanel::expand_filament_loading, this);

    auto sizer_box = new wxBoxSizer(wxVERTICAL);

    StateColor box_colour(std::pair<wxColour, int>(*wxWHITE, StateColor::Normal));
    StateColor box_border_colour(std::pair<wxColour, int>(STATUS_PANEL_BG, StateColor::Normal));

    m_filament_load_box = new StaticBox(parent);
    m_filament_load_box->SetBackgroundColor(box_colour);
    m_filament_load_box->SetBorderColor(box_border_colour);
    m_filament_load_box->SetCornerRadius(5);
    m_filament_load_box->SetMinSize(wxSize(FromDIP(586), -1));
    m_filament_load_box->SetMaxSize(wxSize(FromDIP(586), -1));
    m_filament_load_box->SetBackgroundColour(*wxWHITE);
    m_filament_load_box->SetSizer(sizer_box);

    m_filament_step = new FilamentLoad(m_filament_load_box, wxID_ANY);
    m_filament_step->SetDoubleBuffered(true);
    m_filament_step->SetBackgroundColour(*wxWHITE);

    m_filament_load_img = new wxStaticBitmap(m_filament_load_box, wxID_ANY, wxNullBitmap);
    m_filament_load_img->SetBackgroundColour(*wxWHITE);

    wxBoxSizer *steps_sizer = new wxBoxSizer(wxHORIZONTAL);
    steps_sizer->Add(m_filament_step, 0, wxALIGN_LEFT, FromDIP(20));
    steps_sizer->Add(m_filament_load_img, 0, wxALIGN_TOP, FromDIP(30));
    steps_sizer->AddStretchSpacer();

    StateColor btn_bd_white(std::pair<wxColour, int>(wxColour(255, 255, 254), StateColor::Disabled), std::pair<wxColour, int>(wxColour(38, 46, 48), StateColor::Enabled));
    StateColor btn_text_white(std::pair<wxColour, int>(wxColour(255, 255, 254), StateColor::Disabled), std::pair<wxColour, int>(wxColour(38, 46, 48), StateColor::Enabled));
    StateColor btn_bg_white(std::pair<wxColour, int>(AMS_CONTROL_DISABLE_COLOUR, StateColor::Disabled), std::pair<wxColour, int>(AMS_CONTROL_DISABLE_COLOUR, StateColor::Pressed),
                            std::pair<wxColour, int>(AMS_CONTROL_DEF_BLOCK_BK_COLOUR, StateColor::Hovered),
                            std::pair<wxColour, int>(AMS_CONTROL_WHITE_COLOUR, StateColor::Normal));

    wxBoxSizer* fila_change_sizer = new wxBoxSizer(wxHORIZONTAL);

    m_button_retry = new Button(m_filament_load_box, _L("Retry"));
    m_button_retry->SetFont(Label::Body_13);
    m_button_retry->SetBorderColor(btn_bd_white);
    m_button_retry->SetTextColor(btn_text_white);
    m_button_retry->SetMinSize(wxSize(FromDIP(80), FromDIP(31)));
    m_button_retry->SetBackgroundColor(btn_bg_white);
    // m_button_retry->Hide();

    m_button_retry->Bind(wxEVT_BUTTON, [this](wxCommandEvent &e) {
        BOOST_LOG_TRIVIAL(info) << "on_ams_retry";
        if (obj) { obj->command_ams_control("resume"); }
    });

    m_fila_change_abort = new Button(m_filament_load_box, _L("Stop"));
    m_fila_change_abort->SetFont(Label::Body_13);
    m_fila_change_abort->SetBorderColor(btn_bd_white);
    m_fila_change_abort->SetTextColor(btn_text_white);
    m_fila_change_abort->SetMinSize(wxSize(FromDIP(80), FromDIP(31)));
    m_fila_change_abort->SetBackgroundColor(btn_bg_white);
    m_fila_change_abort->Hide();

    m_fila_change_abort->Bind(wxEVT_BUTTON, [this](wxCommandEvent &e) {
        BOOST_LOG_TRIVIAL(info) << "on_ams_abort";
        if (obj) { obj->command_ams_control("abort"); }
    });

    fila_change_sizer->Add(m_button_retry, 0, wxRIGHT, FromDIP(7));
    fila_change_sizer->Add(m_fila_change_abort, 0, wxLEFT, FromDIP(7));

    sizer_box->Add(steps_sizer, 0, wxEXPAND | wxALIGN_LEFT | wxTOP, FromDIP(5));
    sizer_box->Add(fila_change_sizer, 0, wxLEFT, FromDIP(28));
    sizer_box->Add(0, 0, 0, wxTOP, FromDIP(5));
    m_filament_load_box->SetBackgroundColour(*wxWHITE);
    m_filament_load_box->Layout();
    m_filament_load_box->Fit();
    m_filament_load_box->Hide();
    sizer->Add(m_scale_panel, 0, wxALIGN_CENTER_HORIZONTAL | wxTOP, FromDIP(5));
    sizer->Add(m_filament_load_box, 0, wxALIGN_CENTER_HORIZONTAL | wxALL, 0);
    return sizer;
}

void StatusBasePanel::expand_filament_loading(wxMouseEvent &e)
{
    auto tag_show = false;
    if (m_filament_load_box->IsShown()) {
        tag_show = false;
        m_img_filament_loading->SetBitmap(create_scaled_bitmap("filament_load_fold", this, 24));
    } else {
        tag_show = true;
        m_img_filament_loading->SetBitmap(create_scaled_bitmap("filament_load_expand", this, 24));
    }

    if (obj) {
        static int load_img_size = 215;
        const auto &ext_system    = obj->GetExtderSystem();
        int cur_ext_id = (ext_system && ext_system->GetTotalExtderCount() > 1) ? ext_system->GetCurrentExtderId() : 0;
        bool has_nozzle_rack = obj->GetNozzleSystem()->GetNozzleRack()->IsSupported();
        std::string img_name = DevPrinterConfigUtil::get_filament_load_img(obj->printer_type, cur_ext_id, has_nozzle_rack);

        if (!img_name.empty()) {
            try {
                m_filament_load_img->SetBitmap(create_scaled_bitmap(img_name, this, load_img_size));
            } catch (const std::exception& e) {
                BOOST_LOG_TRIVIAL(error) << "Failed to load filament image: error";
            } catch (...) {
                BOOST_LOG_TRIVIAL(error) << "Failed to load filament image: unknown error";
            }
        }
        m_fila_change_abort->Show(obj->is_support_fila_change_abort || DevPrinterConfigUtil::support_ams_fila_change_abort(obj->printer_type));
    }

    m_filament_load_box->Show(tag_show);
    /// m_button_retry->Show(tag_show);
    m_filament_step->Show(tag_show);
    Layout();
    Fit();
    wxGetApp().mainframe->m_monitor->get_status_panel()->Layout();
    wxGetApp().mainframe->m_monitor->Layout();
}

void StatusBasePanel::show_ams_group(bool show)
{
    if (m_ams_control->IsShown() != show) {
        m_ams_control->Show(show);
        m_ams_control->Layout();
        m_ams_control->Fit();
        Layout();
        Fit();
        wxGetApp().mainframe->m_monitor->Layout();
    }

    if (show && m_ams_rack_switch->IsShown() && (m_ams_rack_switch->switch_left != true)) { return; }

    if (m_ams_control_box->IsShown() != show) {
        m_ams_control_box->Show(show);
        m_ams_control->Layout();
        m_ams_control->Fit();
        Layout();
        Fit();
        wxGetApp().mainframe->m_monitor->Layout();
    }
}

void StatusBasePanel::show_filament_load_group(bool show)
{
    if (m_scale_panel->IsShown() != show) {
        m_scale_panel->Show(show);
        if (!show) {
            m_img_filament_loading->SetBitmap(create_scaled_bitmap("filament_load_fold", this, 24));
            m_img_filament_loading->Refresh();
        }

        // m_scale_panel control the display of m_filament_load_box
        if (!show && m_filament_load_box->IsShown()) { m_filament_load_box->Show(false); }

        auto cur_ext = obj->GetExtderSystem()->GetCurrentExtder();
        m_filament_step->SetupSteps(obj, cur_ext ? cur_ext->HasFilamentInExt() : false);

        Layout();
        Fit();
        
        wxGetApp().mainframe->m_monitor->get_status_panel()->Layout();
        wxGetApp().mainframe->m_monitor->Layout();
    }
}

void StatusBasePanel::jump_to_Rack()
{
    if (obj && obj->GetNozzleRack()->IsSupported()) {
        m_ams_rack_switch->updateState("right");
        m_ams_control_box->Show(false);
        m_panel_nozzle_rack->Show(true);
        Layout();
    }
}

void StatusBasePanel::on_ams_rack_switch(wxCommandEvent &e)
{
    if (!m_ams_control_box->IsShown() && e.GetInt() == 1) {
        m_ams_control_box->Show(e.GetInt() == 1);
        m_panel_nozzle_rack->Show(e.GetInt() == 0);
        Layout();
    } else if (!m_panel_nozzle_rack->IsShown() && e.GetInt() == 0) {
        m_ams_control_box->Show(e.GetInt() == 1);
        m_panel_nozzle_rack->Show(e.GetInt() == 0);
        Layout();
    }

    e.Skip();
}

void StatusBasePanel::on_control_tab(wxCommandEvent& event)
{
    tabSiwtch(m_control_tab,m_control_panel);
    Layout();
}

void StatusBasePanel::on_model_tab(wxCommandEvent& event)
{
	tabSiwtch(m_model_tab, m_model_panel);
    Layout();
    //y84
    if (m_file_list_tab_opened_cb)
        m_file_list_tab_opened_cb();
}

void StatusBasePanel::on_timelapse_tab(wxCommandEvent& event)
{
	tabSiwtch(m_timelapse_tab, m_timelapse_host);
    Layout();
//y84
    if (m_file_list_tab_opened_cb)
        m_file_list_tab_opened_cb();
}

//y84
bool StatusBasePanel::is_model_list_visible() const
{
    return m_model_panel != nullptr && m_model_panel->IsShown();
}

//y84
bool StatusBasePanel::is_timelapse_list_visible() const
{
    return m_timelapse_host != nullptr && m_timelapse_host->IsShown();
}

//cj_3
void StatusBasePanel::sync_model_file_toolbar(int select_num)
{
    (void)select_num;
    const wxColour k_tool_blue(68, 121, 251);
    const wxColour k_tool_disabled(196, 196, 196);

    //cj_3
    // Disable both refresh tools while either file list has an active download.
    const bool any_file_list_downloading =
        (m_model_panel && m_model_panel->HasActiveFileDownload()) ||
        (m_timelapse_host && m_timelapse_host->HasActiveFileDownload());
    if (m_model_flash_btn) {
        m_model_flash_btn->SetToolBg(any_file_list_downloading ? k_tool_disabled : k_tool_blue);
        m_model_flash_btn->Enable(!any_file_list_downloading);
    }
    if (m_timelapse_flash_btn) {
        m_timelapse_flash_btn->SetToolBg(any_file_list_downloading ? k_tool_disabled : k_tool_blue);
        m_timelapse_flash_btn->Enable(!any_file_list_downloading);
    }
}

//cj_3
void StatusBasePanel::sync_timelapse_file_toolbar(int select_num)
{
    const bool has = select_num > 0;
    const wxColour k_tool_blue(68, 121, 251);
    const wxColour k_tool_disabled(196, 196, 196);
    const wxColour k_tool_delete_red(255, 77, 77);

    //cj_4
    if (m_timelapse_flash_btn) {
        m_timelapse_flash_btn->Show(!has);
    }
    if (m_timelapse_delete_btn) {
        m_timelapse_delete_btn->Show(has);
        m_timelapse_delete_btn->SetToolBg(has ? k_tool_delete_red : k_tool_disabled);
        m_timelapse_delete_btn->Enable(has);
    }
    const bool any_file_list_downloading =
        (m_model_panel && m_model_panel->HasActiveFileDownload()) ||
        (m_timelapse_host && m_timelapse_host->HasActiveFileDownload());
    if (m_model_flash_btn) {
        m_model_flash_btn->SetToolBg(any_file_list_downloading ? k_tool_disabled : k_tool_blue);
        m_model_flash_btn->Enable(!any_file_list_downloading);
    }
    if (m_timelapse_flash_btn) {
        m_timelapse_flash_btn->SetToolBg(any_file_list_downloading ? k_tool_disabled : k_tool_blue);
        m_timelapse_flash_btn->Enable(!any_file_list_downloading);
    }
    if (m_timelapse_button_panel)
        m_timelapse_button_panel->Layout();
}

void StatusBasePanel::on_timelapse_checkchange(wxCommandEvent& event)
{
    sync_timelapse_file_toolbar(event.GetInt());
}

void StatusBasePanel::tabSiwtch(Button* button, wxPanel* panel)
{
	auto setButtonNormal = [](Button* btn, wxPanel* pnl) {
		if (btn == nullptr || pnl == nullptr) {
			return;
		}
        btn->SetBackgroundColorNormal(wxColour(238, 238, 238));
        btn->SetTextColorNormal(wxColour(153, 153, 153));
        pnl->Hide();
	};
    m_model_button_panel->Hide();
    m_timelapse_button_panel->Hide();

	setButtonNormal(m_control_tab, m_control_panel);
	setButtonNormal(m_model_tab, m_model_panel);
	setButtonNormal(m_timelapse_tab, m_timelapse_host);

	button->SetBackgroundColorNormal(wxColour(68, 121, 251));
	button->SetTextColorNormal(wxColour(255, 255, 255));
    panel->Show();

    if (panel == m_model_panel) {
        m_model_button_panel->Show(true);
    } else if (panel == m_timelapse_host) {
        m_timelapse_button_panel->Show(true);
    }

    m_panel_control_title->Layout();
}

//cj_1
void StatusBasePanel::update_temp_data(std::string nozzle, std::string bed, std::string chamber)
{
	m_tempCtrl_nozzle->SetLabel(wxString(nozzle));
	m_tempCtrl_bed->SetLabel(wxString(bed));
	m_tempCtrl_chamber->SetLabel(wxString(chamber));

    
    //m_tempCtrl_nozzle->setValue
}

void StatusBasePanel::update_temp_target(std::string nozzle, std::string bed, std::string chamber)
{
    m_tempCtrl_nozzle->SetTagTemp(wxString(nozzle));
	m_tempCtrl_bed->SetTagTemp(wxString(bed)); 
	m_tempCtrl_chamber->SetTagTemp(wxString(chamber));
}

//y76
void StatusBasePanel::update_light_status(bool on){
    m_switch_lamp->SetValue(on);
}

//y84
void StatusPanel::update_camera_state(std::shared_ptr<QDSDevice> obj){
    if (!obj) return;

    // // sdcard
    // auto sdcard_state = obj->GetStorage()->get_sdcard_state();
    // if (m_last_sdcard != sdcard_state) {
    //     if (sdcard_state == DevStorage::NO_SDCARD) {
    //         m_bitmap_sdcard_img->SetBitmap(m_bitmap_sdcard_state_no.bmp());
    //         m_bitmap_sdcard_img->SetToolTip(_L("No Storage"));
    //     } else if (sdcard_state == DevStorage::HAS_SDCARD_NORMAL) {
    //         m_bitmap_sdcard_img->SetBitmap(m_bitmap_sdcard_state_normal.bmp());
    //         m_bitmap_sdcard_img->SetToolTip(_L("Storage"));
    //     } else if (sdcard_state == DevStorage::HAS_SDCARD_ABNORMAL) {
    //         m_bitmap_sdcard_img->SetBitmap(m_bitmap_sdcard_state_abnormal.bmp());
    //         m_bitmap_sdcard_img->SetToolTip(_L("Storage Abnormal"));
    //     } else {
    //         m_bitmap_sdcard_img->SetBitmap(m_bitmap_sdcard_state_normal.bmp());
    //         m_bitmap_sdcard_img->SetToolTip(_L("Storage"));
    //     }
    //     m_last_sdcard = sdcard_state;
    //     m_panel_monitoring_title->Layout();
    // }

    // recording
    // if (m_last_recording != (obj->is_recording() ? 1 : 0)) {
    //     if (obj->is_recording()) {
    //         m_bitmap_recording_img->SetBitmap(m_bitmap_recording_on.bmp());
    //     } else {
    //         m_bitmap_recording_img->SetBitmap(m_bitmap_recording_off.bmp());
    //     }
    //     m_last_recording = obj->is_recording() ? 1 : 0;
    // }

    // if (!m_bitmap_recording_img->IsShown()) {
    //     m_bitmap_recording_img->Show();
    //     m_panel_monitoring_title->Layout();
    // }

    /*if (m_bitmap_recording_img->IsShown())
        m_bitmap_recording_img->Hide();*/

    // timelapse
    // 后续机型添加support_time之后修改为判断条件
    if (true) {
        if (m_last_timelapse != (obj->timelapse_state ? 1 : 0)) {
            if (obj->timelapse_state) {
                m_bitmap_timelapse_img->SetBitmap(m_bitmap_timelapse_on.bmp());
            } else {
                m_bitmap_timelapse_img->SetBitmap(m_bitmap_timelapse_off.bmp());
            }
            m_last_timelapse = obj->timelapse_state ? 1 : 0;
        }

        if (!m_bitmap_timelapse_img->IsShown()) {
            m_bitmap_timelapse_img->Show();
            m_panel_monitoring_title->Layout();
        }
    } else {
        if (m_bitmap_timelapse_img->IsShown()) {
            m_bitmap_timelapse_img->Hide();
            m_panel_monitoring_title->Layout();
        }
    }

    // // vcamera
    // if (obj->virtual_camera) {
    //     if (m_last_vcamera != (m_media_play_ctrl->IsStreaming() ? 1 : 0)) {
    //         if (m_media_play_ctrl->IsStreaming()) {
    //             m_bitmap_vcamera_img->SetBitmap(m_bitmap_vcamera_on.bmp());
    //         } else {
    //             m_bitmap_vcamera_img->SetBitmap(m_bitmap_vcamera_off.bmp());
    //         }
    //         m_last_vcamera = m_media_play_ctrl->IsStreaming() ? 1 : 0;
    //     }

    //     if (!m_bitmap_vcamera_img->IsShown()) {
    //         m_bitmap_vcamera_img->Show();
    //         m_panel_monitoring_title->Layout();
    //     }
    // } else {
    //     if (m_bitmap_vcamera_img->IsShown()) {
    //         m_bitmap_vcamera_img->Hide();
    //         m_panel_monitoring_title->Layout();
    //     }
    // }

    // // camera setting
    // if (m_camera_popup && m_camera_popup->IsShown()) {
    //     bool show_vcamera = m_media_play_ctrl->IsStreaming();
    //     m_camera_popup->update(show_vcamera);
    // }

    // fullscreen button: enable only when media is playing
    if (m_camera_fullscreen_button) {
        bool playing = m_media_ctrl && m_media_ctrl->GetState() == wxMEDIASTATE_PLAYING;
        if (m_camera_fullscreen_button->IsEnabled() != playing) {
            m_camera_fullscreen_button->Enable(playing);
            m_camera_fullscreen_button->Refresh();
        }
    }
}

void StatusPanel::update_camera_state(MachineObject* obj)
{
    if (!obj) return;

    // sdcard
    auto sdcard_state = obj->GetStorage()->get_sdcard_state();
    if (m_last_sdcard != sdcard_state) {
        if (sdcard_state == DevStorage::NO_SDCARD) {
            m_bitmap_sdcard_img->SetBitmap(m_bitmap_sdcard_state_no.bmp());
            m_bitmap_sdcard_img->SetToolTip(_L("No Storage"));
        } else if (sdcard_state == DevStorage::HAS_SDCARD_NORMAL) {
            m_bitmap_sdcard_img->SetBitmap(m_bitmap_sdcard_state_normal.bmp());
            m_bitmap_sdcard_img->SetToolTip(_L("Storage"));
        } else if (sdcard_state == DevStorage::HAS_SDCARD_ABNORMAL) {
            m_bitmap_sdcard_img->SetBitmap(m_bitmap_sdcard_state_abnormal.bmp());
            m_bitmap_sdcard_img->SetToolTip(_L("Storage Abnormal"));
        } else {
            m_bitmap_sdcard_img->SetBitmap(m_bitmap_sdcard_state_normal.bmp());
            m_bitmap_sdcard_img->SetToolTip(_L("Storage"));
        }
        m_last_sdcard = sdcard_state;
        m_panel_monitoring_title->Layout();
    }

    // recording
    if (m_last_recording != (obj->is_recording() ? 1 : 0)) {
        if (obj->is_recording()) {
            m_bitmap_recording_img->SetBitmap(m_bitmap_recording_on.bmp());
        } else {
            m_bitmap_recording_img->SetBitmap(m_bitmap_recording_off.bmp());
        }
        m_last_recording = obj->is_recording() ? 1 : 0;
    }

    if (!m_bitmap_recording_img->IsShown()) {
        m_bitmap_recording_img->Show();
        m_panel_monitoring_title->Layout();
    }

    /*if (m_bitmap_recording_img->IsShown())
        m_bitmap_recording_img->Hide();*/

    // timelapse
    if (obj->is_support_timelapse) {
        if (m_last_timelapse != (obj->is_timelapse() ? 1 : 0)) {
            if (obj->is_timelapse()) {
                m_bitmap_timelapse_img->SetBitmap(m_bitmap_timelapse_on.bmp());
            } else {
                m_bitmap_timelapse_img->SetBitmap(m_bitmap_timelapse_off.bmp());
            }
            m_last_timelapse = obj->is_timelapse() ? 1 : 0;
        }

        if (!m_bitmap_timelapse_img->IsShown()) {
            m_bitmap_timelapse_img->Show();
            m_panel_monitoring_title->Layout();
        }
    } else {
        if (m_bitmap_timelapse_img->IsShown()) {
            m_bitmap_timelapse_img->Hide();
            m_panel_monitoring_title->Layout();
        }
    }

    // vcamera
    if (obj->virtual_camera) {
        if (m_last_vcamera != (m_media_play_ctrl->IsStreaming() ? 1 : 0)) {
            if (m_media_play_ctrl->IsStreaming()) {
                m_bitmap_vcamera_img->SetBitmap(m_bitmap_vcamera_on.bmp());
            } else {
                m_bitmap_vcamera_img->SetBitmap(m_bitmap_vcamera_off.bmp());
            }
            m_last_vcamera = m_media_play_ctrl->IsStreaming() ? 1 : 0;
        }

        if (!m_bitmap_vcamera_img->IsShown()) {
            m_bitmap_vcamera_img->Show();
            m_panel_monitoring_title->Layout();
        }
    } else {
        if (m_bitmap_vcamera_img->IsShown()) {
            m_bitmap_vcamera_img->Hide();
            m_panel_monitoring_title->Layout();
        }
    }

    // camera setting
    if (m_camera_popup && m_camera_popup->IsShown()) {
        bool show_vcamera = m_media_play_ctrl->IsStreaming();
        m_camera_popup->update(show_vcamera);
    }

    // fullscreen button: enable only when media is playing
    if (m_camera_fullscreen_button) {
        bool playing = m_media_ctrl && m_media_ctrl->GetState() == wxMEDIASTATE_PLAYING;
        if (m_camera_fullscreen_button->IsEnabled() != playing) {
            m_camera_fullscreen_button->Enable(playing);
            m_camera_fullscreen_button->Refresh();
        }
    }
}

StatusPanel::StatusPanel(wxWindow *parent, wxWindowID id, const wxPoint &pos, const wxSize &size, long style, const wxString &name)
    : StatusBasePanel(parent, id, pos, size, style)
{
    init_scaled_buttons();
    m_buttons.push_back(m_bpButton_z_10);
    m_buttons.push_back(m_bpButton_z_1);
    m_buttons.push_back(m_bpButton_z_down_1);
    m_buttons.push_back(m_bpButton_z_down_10);
    m_buttons.push_back(m_bpButton_e_10);
    m_buttons.push_back(m_bpButton_e_down_10);

    obj                     = nullptr;
    m_score_data            = new ScoreData;
    m_score_data->rating_id = -1;
    /* set default values */
    m_switch_lamp->SetValue(false);
    /*m_switch_printing_fan->SetValue(false);
    m_switch_nozzle_fan->SetValue(false);
    m_switch_cham_fan->SetValue(false);*/
    // m_switch_fan->SetValue(false);

    /* set default enable state */
    m_project_task_panel->enable_partskip_button(nullptr, false);
    m_project_task_panel->enable_pause_resume_button(false, "resume_disable");
    m_project_task_panel->enable_abort_button(false);

    Bind(wxEVT_WEBREQUEST_STATE, &StatusPanel::on_webrequest_state, this);

    Bind(wxCUSTOMEVT_SET_TEMP_FINISH, [this](wxCommandEvent e) {
        int id = e.GetInt();
        if (id == m_tempCtrl_bed->GetType()) {
            on_set_bed_temp();
        } else if (id == m_tempCtrl_nozzle->GetType()) {
            if (e.GetString() == wxString::Format("%d", MAIN_EXTRUDER_ID)) {
                on_set_nozzle_temp(MAIN_EXTRUDER_ID);
            } else if (e.GetString() == wxString::Format("%d", DEPUTY_EXTRUDER_ID)) {
                on_set_nozzle_temp(DEPUTY_EXTRUDER_ID);
            } else {
                on_set_nozzle_temp(UNIQUE_EXTRUDER_ID); // there is only one nozzle
            }
        } else if (id == m_tempCtrl_chamber->GetType()) {
            if (!m_tempCtrl_chamber->IsOnChanging()) {
                m_tempCtrl_chamber->SetOnChanging();
                on_set_chamber_temp();
                m_tempCtrl_chamber->ReSetOnChanging();
            }
        }
    });

    // Connect Events
    m_project_task_panel->get_bitmap_thumbnail()->Connect(wxEVT_LEFT_DOWN, wxMouseEventHandler(StatusPanel::refresh_thumbnail_webrequest), NULL, this);
    m_project_task_panel->get_partskip_button()->Connect(wxEVT_LEFT_DOWN, wxCommandEventHandler(StatusPanel::on_subtask_partskip), NULL, this);
    m_project_task_panel->get_pause_resume_button()->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_subtask_pause_resume), NULL, this);
    m_project_task_panel->get_abort_button()->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_subtask_abort), NULL, this);
    m_project_task_panel->get_market_scoring_button()->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_market_scoring), NULL, this);
    m_project_task_panel->get_market_retry_buttom()->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_market_retry), NULL, this);
    m_project_task_panel->get_clean_button()->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_print_error_clean), NULL, this);

    //m_setting_button->Connect(wxEVT_LEFT_DOWN, wxMouseEventHandler(StatusPanel::on_camera_enter), NULL, this);
    //m_setting_button->Connect(wxEVT_LEFT_DCLICK, wxMouseEventHandler(StatusPanel::on_camera_enter), NULL, this);

    m_camera_fullscreen_button->Connect(wxEVT_LEFT_DOWN, wxMouseEventHandler(StatusBasePanel::on_camera_fullscreen), NULL, this);
    m_camera_fullscreen_button->Connect(wxEVT_LEFT_DCLICK, wxMouseEventHandler(StatusBasePanel::on_camera_fullscreen), NULL, this);
    m_tempCtrl_bed->Connect(wxEVT_KILL_FOCUS, wxFocusEventHandler(StatusPanel::on_bed_temp_kill_focus), NULL, this);
    m_tempCtrl_bed->Connect(wxEVT_SET_FOCUS, wxFocusEventHandler(StatusPanel::on_bed_temp_set_focus), NULL, this);
    m_tempCtrl_nozzle->Connect(wxEVT_KILL_FOCUS, wxFocusEventHandler(StatusPanel::on_nozzle_temp_kill_focus), NULL, this);
    m_tempCtrl_nozzle->Connect(wxEVT_SET_FOCUS, wxFocusEventHandler(StatusPanel::on_nozzle_temp_set_focus), NULL, this);
    m_tempCtrl_nozzle_deputy->Connect(wxEVT_KILL_FOCUS, wxFocusEventHandler(StatusPanel::on_nozzle_temp_kill_focus), NULL, this);
    m_tempCtrl_nozzle_deputy->Connect(wxEVT_SET_FOCUS, wxFocusEventHandler(StatusPanel::on_nozzle_temp_set_focus), NULL, this);
    m_tempCtrl_chamber->Connect(wxEVT_KILL_FOCUS, wxFocusEventHandler(StatusPanel::on_cham_temp_kill_focus), NULL, this);
    m_tempCtrl_chamber->Connect(wxEVT_SET_FOCUS, wxFocusEventHandler(StatusPanel::on_cham_temp_set_focus), NULL, this);
    m_switch_lamp->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_lamp_switch), NULL, this);
    // m_switch_nozzle_fan->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_nozzle_fan_switch), NULL, this); // TODO
    // m_switch_printing_fan->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_nozzle_fan_switch), NULL, this);
    // m_switch_cham_fan->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_nozzle_fan_switch), NULL, this);

    m_switch_fan->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_nozzle_fan_switch), NULL, this); // TODO
    // m_switch_fan->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_nozzle_fan_switch), NULL, this);
    // m_switch_fan->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_nozzle_fan_switch), NULL, this);

    m_bpButton_xy->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_axis_ctrl_xy), NULL, this); // TODO
    m_bpButton_z_10->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_axis_ctrl_z_up_10), NULL, this);
    m_bpButton_z_1->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_axis_ctrl_z_up_1), NULL, this);
    m_bpButton_z_down_1->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_axis_ctrl_z_down_1), NULL, this);
    m_bpButton_z_down_10->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_axis_ctrl_z_down_10), NULL, this);
    m_bpButton_e_10->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_axis_ctrl_e_up_10), NULL, this);
    m_bpButton_e_down_10->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_axis_ctrl_e_down_10), NULL, this);
    m_nozzle_btn_panel->Connect(wxCUSTOMEVT_SWITCH_POS, wxCommandEventHandler(StatusPanel::on_nozzle_selected), NULL, this);

    m_timelapse_delete_btn->Bind(wxEVT_BUTTON, &StatusPanel::on_del_timelapse, this);
    //cj_4
    Bind(EVT_TIMELAPSE_REQUEST_DELETE, &StatusPanel::on_timelapse_request_delete_ui, this);

    Bind(EVT_AMS_EXTRUSION_CALI, &StatusPanel::on_filament_extrusion_cali, this);
    Bind(EVT_AMS_LOAD, &StatusPanel::on_ams_load, this);
    Bind(EVT_AMS_UNLOAD, &StatusPanel::on_ams_unload, this);
    //cj_3
    Bind(EVT_AMS_EJECT, &StatusPanel::on_ams_eject, this);
    Bind(EVT_AMS_SWITCH, &StatusPanel::on_ams_switch, this);
    Bind(EVT_AMS_FILAMENT_BACKUP, &StatusPanel::on_ams_filament_backup, this);
    Bind(EVT_AMS_SETTINGS, &StatusPanel::on_ams_setting_click, this);
    Bind(EVT_AMS_REFRESH_RFID, &StatusPanel::on_ams_refresh_rfid, this);
    Bind(EVT_AMS_ON_SELECTED, &StatusPanel::on_ams_selected, this);
    Bind(EVT_AMS_ON_FILAMENT_EDIT, &StatusPanel::on_filament_edit, this);
    Bind(EVT_VAMS_ON_FILAMENT_EDIT, &StatusPanel::on_ext_spool_edit, this);
    // Bind(EVT_VAMS_ON_FILAMENT_EDIT, &StatusPanel::on_filament_edit, this);
    Bind(EVT_AMS_GUIDE_WIKI, &StatusPanel::on_ams_guide, this);
    Bind(EVT_AMS_RETRY, &StatusPanel::on_ams_retry, this);
    Bind(EVT_FAN_CHANGED, &StatusPanel::on_fan_changed, this);
    Bind(EVT_SECONDARY_CHECK_RESUME, &StatusPanel::on_subtask_pause_resume, this);
    Bind(EVT_SECONDARY_CHECK_RETRY, [this](auto &e) { if (m_ams_control) { m_ams_control->on_retry(); }});
    Bind(EVT_SELECTED_TYPE, &StatusPanel::on_selected_type, this);
    //cj_1: color/type/vendor are sent as a single EVTSET_FILAMENT_INFO from
    // AMSMaterialsSetting::on_select_ok (see PrinterTaskDispatcher), so no per-field forwarders here.

    //cj_1
    //Bind()

    m_switch_speed->Connect(wxEVT_LEFT_DOWN, wxCommandEventHandler(StatusPanel::on_switch_speed), NULL, this);
    m_calibration_btn->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_start_calibration), NULL, this);
    m_options_btn->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_show_print_options), NULL, this);
    m_safety_btn->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_show_safety_options), NULL, this);
    m_parts_btn->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_show_parts_options), NULL, this);

//cj_1
	m_ams_control->EnableLoadFilamentBtn(false, "", "", "");
	m_ams_control->EnableUnLoadFilamentBtn(false, "", "", "");
    //cj_3
    m_ams_control->EnableEjectFilamentBtn(false, "", "", "");

    //y84
    rescale_camera_icons();
}

StatusPanel::~StatusPanel()
{
    // Disconnect Events
    m_project_task_panel->get_bitmap_thumbnail()->Disconnect(wxEVT_LEFT_DOWN, wxMouseEventHandler(StatusPanel::refresh_thumbnail_webrequest), NULL, this);
    m_project_task_panel->get_partskip_button()->Disconnect(wxEVT_LEFT_DOWN, wxCommandEventHandler(StatusPanel::on_subtask_partskip), NULL, this);
    m_project_task_panel->get_pause_resume_button()->Disconnect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_subtask_pause_resume), NULL, this);
    m_project_task_panel->get_abort_button()->Disconnect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_subtask_abort), NULL, this);
    m_project_task_panel->get_market_scoring_button()->Disconnect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_market_scoring), NULL, this);
    m_project_task_panel->get_market_retry_buttom()->Disconnect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_market_retry), NULL, this);
    m_project_task_panel->get_clean_button()->Disconnect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_print_error_clean), NULL, this);

    //m_setting_button->Disconnect(wxEVT_LEFT_DOWN, wxMouseEventHandler(StatusPanel::on_camera_enter), NULL, this);
    //m_setting_button->Disconnect(wxEVT_LEFT_DCLICK, wxMouseEventHandler(StatusPanel::on_camera_enter), NULL, this);

    if (m_camera_fullscreen_button) {
        m_camera_fullscreen_button->Disconnect(wxEVT_LEFT_DOWN, wxMouseEventHandler(StatusBasePanel::on_camera_fullscreen), NULL, this);
        m_camera_fullscreen_button->Disconnect(wxEVT_LEFT_DCLICK, wxMouseEventHandler(StatusBasePanel::on_camera_fullscreen), NULL, this);
    }
    m_tempCtrl_bed->Disconnect(wxEVT_KILL_FOCUS, wxFocusEventHandler(StatusPanel::on_bed_temp_kill_focus), NULL, this);
    m_tempCtrl_bed->Disconnect(wxEVT_SET_FOCUS, wxFocusEventHandler(StatusPanel::on_bed_temp_set_focus), NULL, this);
    m_tempCtrl_nozzle->Disconnect(wxEVT_KILL_FOCUS, wxFocusEventHandler(StatusPanel::on_nozzle_temp_kill_focus), NULL, this);
    m_tempCtrl_nozzle->Disconnect(wxEVT_SET_FOCUS, wxFocusEventHandler(StatusPanel::on_nozzle_temp_set_focus), NULL, this);

    m_tempCtrl_nozzle_deputy->Disconnect(wxEVT_KILL_FOCUS, wxFocusEventHandler(StatusPanel::on_nozzle_temp_kill_focus), NULL, this);
    m_tempCtrl_nozzle_deputy->Disconnect(wxEVT_SET_FOCUS, wxFocusEventHandler(StatusPanel::on_nozzle_temp_set_focus), NULL, this);

    m_switch_lamp->Disconnect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_lamp_switch), NULL, this);
    /*m_switch_nozzle_fan->Disconnect(wxEVT_COMMAND_TOGGLEBUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_nozzle_fan_switch), NULL, this);
    m_switch_printing_fan->Disconnect(wxEVT_COMMAND_TOGGLEBUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_nozzle_fan_switch), NULL, this);
    m_switch_cham_fan->Disconnect(wxEVT_COMMAND_TOGGLEBUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_nozzle_fan_switch), NULL, this);*/

    // m_switch_fan->Disconnect(wxEVT_COMMAND_TOGGLEBUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_nozzle_fan_switch), NULL, this);
    // m_switch_fan->Disconnect(wxEVT_COMMAND_TOGGLEBUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_nozzle_fan_switch), NULL, this);
    m_switch_fan->Disconnect(wxEVT_COMMAND_TOGGLEBUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_nozzle_fan_switch), NULL, this);

    m_bpButton_xy->Disconnect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_axis_ctrl_xy), NULL, this);
    m_bpButton_z_10->Disconnect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_axis_ctrl_z_up_10), NULL, this);
    m_bpButton_z_1->Disconnect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_axis_ctrl_z_up_1), NULL, this);
    m_bpButton_z_down_1->Disconnect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_axis_ctrl_z_down_1), NULL, this);
    m_bpButton_z_down_10->Disconnect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_axis_ctrl_z_down_10), NULL, this);
    m_bpButton_e_10->Disconnect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_axis_ctrl_e_up_10), NULL, this);
    m_bpButton_e_down_10->Disconnect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_axis_ctrl_e_down_10), NULL, this);
    m_nozzle_btn_panel->Disconnect(wxCUSTOMEVT_SWITCH_POS, wxCommandEventHandler(StatusPanel::on_nozzle_selected), NULL, this);
    m_switch_speed->Disconnect(wxEVT_LEFT_DOWN, wxCommandEventHandler(StatusPanel::on_switch_speed), NULL, this);
    m_calibration_btn->Disconnect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_start_calibration), NULL, this);
    m_options_btn->Disconnect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_show_print_options), NULL, this);
    m_safety_btn->Disconnect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_show_safety_options), NULL, this);
    m_parts_btn->Disconnect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(StatusPanel::on_show_parts_options), NULL, this);

    // remove warning dialogs
    if (abort_dlg != nullptr) delete abort_dlg;

    if (ctrl_e_hint_dlg != nullptr) delete ctrl_e_hint_dlg;

    if (sdcard_hint_dlg != nullptr) delete sdcard_hint_dlg;

    if (m_score_data != nullptr) { delete m_score_data; }
}

//cj_1
void StatusPanel::update_progress(std::string fileName, std::string layer, std::string totalTime, std::string weight, float remainingTime, float progress, std::string msg)
{
    //return;
    if (m_project_task_panel == nullptr) {
        return;
    }
    if (fileName != "") {
        m_project_task_panel->update_subtask_name(from_u8(fileName));
        //m_project_task_panel->update_subtask_name((fileName));
    }
    else {
		m_project_task_panel->update_subtask_name("N/A");
    }
    
    m_project_task_panel->update_layers_num(true,layer);
    if (remainingTime - 0.0 > 0.00001) {
		m_project_task_panel->update_left_time(remainingTime);
    }
    else {
        m_project_task_panel->update_left_time("N/A");
        m_project_task_panel->update_finish_time(NA_STR);
    }
    if (progress - 0.0 > 0.00001) {
        m_project_task_panel->update_progress_percent(wxString::Format(wxT("%d"), (int)(progress * 100)), "%");
    }
    else {
        m_project_task_panel->update_progress_percent("N/A", "");
    }
	m_project_task_panel->update_stage_value(msg, (int)(progress * 100));
    m_project_task_panel->show_priting_use_info(true, totalTime,weight);
    m_project_task_panel->Layout();
    
}

//cj_1
void StatusPanel::update_camera_url(std::string url)
{
    m_media_play_ctrl->setUrl(wxString(url));
}

// cj_1
void StatusPanel::update_print_status(std::string status)
{
    std::string s = status;
    for (auto& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    //cj_3
    m_allow_print_speed_control = (s == "printing" || s == "paused");

    // printing   paused  standby (Moonraker print_stats.state; compare case-insensitive)
    if (s == "standby") {
        m_project_task_panel->enable_pause_resume_button(false, "resume_disable");
		m_project_task_panel->enable_abort_button(false);
		m_project_task_panel->enable_partskip_button(nullptr,false);
    }
    if (s == "printing") {
        m_project_task_panel->enable_pause_resume_button(true, "pause");
		m_project_task_panel->enable_abort_button(true);
		m_project_task_panel->enable_partskip_button(nullptr, true);

    }
	if (s == "paused") {
		m_project_task_panel->enable_pause_resume_button(true, "resume");
		m_project_task_panel->enable_abort_button(true);
		m_project_task_panel->enable_partskip_button(nullptr, true);

	}

	//cj_3
	if (m_monitor_misc_temp_area && m_switch_speed) {
		m_switch_speed->Enable();
		m_switch_speed->SetValue(true);
	}
}

//cj_1 y84
void StatusPanel::update_thumbnail(std::string url)
{
    auto dev_set = wxGetApp().qdsdevmanager->getSelectedDevice();

#if QDT_RELEASE_TO_PUBLIC
    if (dev_set && dev_set->p2p_enable) {

        std::string print_key = dev_set->m_print_filename;
        if (m_p2p_thumbnail_key == print_key) {
            if (print_key.empty()) {
                m_project_task_panel->reset_printing_value();
                m_p2p_thumbnail_key.clear();
            }
            return;
        }

        if (m_thumbnail_loading.load()) {
            return;
        }

        m_p2p_thumbnail_key = print_key;
        m_thumbnail_loading.store(true);

        auto dev_sp = dev_set;
        std::thread([this, dev_sp, print_key]() {
            QIDIFileManager qdsfmsg(dev_sp);
            json imgReq;
            imgReq["method"] = "fetch_printing_thumbnail";
            P2PManager::FileTransferOptions opt;
            opt.timeout = std::chrono::seconds(5);
            opt.send_retries = 1;
            opt.reassemble_by_sequence = false;
            opt.strip_chunk_header = false;

            auto thumb = qdsfmsg.fetchBuffer(imgReq.dump(), opt);
            std::vector<char> png_msg = std::move(thumb.data);
            const bool ok = thumb.ok && !png_msg.empty();

            wxGetApp().CallAfter([this, ok, png_msg = std::move(png_msg), print_key]() {
                if (m_p2p_thumbnail_key != print_key) {
                    m_thumbnail_loading.store(false);
                    return;
                }
                if (ok) {
                    wxMemoryInputStream stream(png_msg.data(), png_msg.size());
                    wxImage image(stream, wxBITMAP_TYPE_ANY);
                    if (image.IsOk()) {
                        wxImage resize_img = image.Scale(m_project_task_panel->get_bitmap_thumbnail()->GetSize().x,
                                                         m_project_task_panel->get_bitmap_thumbnail()->GetSize().y);
                        m_project_task_panel->set_thumbnail_img(resize_img, "");
                    } else {
                        m_p2p_thumbnail_key.clear();
                    }
                } else {
                    BOOST_LOG_TRIVIAL(warning) << "QDSDeviceManager: printing thumbnail fetch failed for device "
                                               << print_key;
                    m_p2p_thumbnail_key.clear();
                }
                m_thumbnail_loading.store(false);
            });
        }).detach();
    }
    else if (m_request_url != wxString(url)) {
        if (url.empty()) {
            m_request_url.clear();
            m_project_task_panel->reset_printing_value();
            return;
        }

        if (m_thumbnail_loading.load()) {
            return;
        }

        if (!dev_set) {
            return;
        }

        m_request_url = wxString(url);

        m_thumbnail_loading.store(true);
        const std::string req_url = url;
        std::thread([this, req_url]() {
            std::vector<char> png_msg;
            const bool ok = QIDIDeviceApi::fetch_url_to_buffer(req_url, png_msg, 30);
            wxGetApp().CallAfter([this, ok, png_msg = std::move(png_msg), req_url]() {
                if (m_request_url != wxString(req_url)) {
                    m_thumbnail_loading.store(false);
                    return;
                }
                if (ok && !png_msg.empty()) {
                    wxMemoryInputStream stream(png_msg.data(), png_msg.size());
                    wxImage image(stream, wxBITMAP_TYPE_ANY);
                    if (image.IsOk()) {
                        wxImage resize_img = image.Scale(m_project_task_panel->get_bitmap_thumbnail()->GetSize().x,
                                                         m_project_task_panel->get_bitmap_thumbnail()->GetSize().y);
                        m_project_task_panel->set_thumbnail_img(resize_img, "");
                        task_thumbnail_state = ThumbnailState::TASK_THUMBNAIL;
                    } else {
                        m_project_task_panel->set_thumbnail_img(m_thumbnail_brokenimg.bmp(), m_thumbnail_brokenimg.name());
                        task_thumbnail_state = ThumbnailState::BROKEN_IMG;
                    }
                } else {
                    BOOST_LOG_TRIVIAL(warning) << "StatusPanel: fetch printing thumbnail failed, url: " << req_url;
                    m_project_task_panel->set_thumbnail_img(m_thumbnail_brokenimg.bmp(), m_thumbnail_brokenimg.name());
                    task_thumbnail_state = ThumbnailState::BROKEN_IMG;
                }
                m_thumbnail_loading.store(false);
            });
        }).detach();
    }
#endif
}

//cj_1
void StatusPanel::update_boxs(std::vector<AMSinfo> boxS, std::vector<AMSinfo> ext_info)
{
    //m_ams
    m_boxS = boxS;
    m_ext_info = ext_info;
    int total_ext_count = 1; // e.g. single toolhead
    std::string dev_id = "device-1234";
    std::string series_name = "QIDI-X";
    std::string printer_type = "X-Max 4";   // Printer art variant for external spool
    m_ams_control->SetAmsModel(DevAmsType::AMS, DevAmsType::EXT_SPOOL);
    m_ams_control->SetData(boxS, ext_info, total_ext_count, dev_id, series_name, printer_type);
    //m_ams_control->Hide();
    m_ams_control->Show();
    //m_ams_control_box->Hide();
    m_ams_control_box->Show();
    m_ams_control->Layout();
    m_ams_control_box->Layout();
    m_ams_control_box->Update();
    m_ams_control_box->Fit();
    Layout();
}

//cj_1
void StatusPanel::update_cur_slot(int curSlotSyncIndex)
{
    m_curSlotSync = curSlotSyncIndex;
    //cj_3
    // Web/box sync: refresh filament path colors and nozzle extrusion UI from the printer-reported slot (same idea as DevExtder in update_ams).
    if (!m_ams_control) {
        return;
    }
    if (curSlotSyncIndex < 0 || curSlotSyncIndex > 16) {
        return;
    }

    const bool has_filament = m_extruder_filament;
    std::string             ams_id;
    std::string             slot_id;

    if (curSlotSyncIndex == 16) {
        if (m_ext_info.empty() || m_ext_info[0].cans.empty()) {
            return;
        }
        ams_id  = m_ext_info[0].ams_id;
        slot_id = m_ext_info[0].cans[0].can_id;
    } else {
        const int amsIndex      = curSlotSyncIndex / 4;
        const int canIndexInAms = curSlotSyncIndex % 4;
        if (amsIndex < 0 || amsIndex >= static_cast<int>(m_boxS.size())) {
            return;
        }
        if (canIndexInAms < 0 || canIndexInAms >= static_cast<int>(m_boxS[amsIndex].cans.size())) {
            return;
        }
        ams_id  = m_boxS[amsIndex].ams_id;
        slot_id = m_boxS[amsIndex].cans[canIndexInAms].can_id;
    }

    if (ams_id == std::to_string(VIRTUAL_TRAY_MAIN_ID) || ams_id == std::to_string(VIRTUAL_TRAY_DEPUTY_ID)) {
        if (has_filament) {
            m_ams_control->SetAmsStep(ams_id, "0", MAIN_EXTRUDER_ID, AMSPassRoadType::AMS_ROAD_TYPE_LOAD, AMSPassRoadSTEP::AMS_ROAD_STEP_COMBO_LOAD_STEP3);
        } else {
            m_ams_control->SetAmsStep(ams_id, slot_id, MAIN_EXTRUDER_ID, AMSPassRoadType::AMS_ROAD_TYPE_UNLOAD, AMSPassRoadSTEP::AMS_ROAD_STEP_NONE);
        }
    } else {
        if (has_filament) {
            m_ams_control->SetAmsStep(ams_id, slot_id, MAIN_EXTRUDER_ID, AMSPassRoadType::AMS_ROAD_TYPE_LOAD, AMSPassRoadSTEP::AMS_ROAD_STEP_COMBO_LOAD_STEP2);
        } else {
            m_ams_control->SetAmsStep(ams_id, slot_id, MAIN_EXTRUDER_ID, AMSPassRoadType::AMS_ROAD_TYPE_UNLOAD, AMSPassRoadSTEP::AMS_ROAD_STEP_NONE);
        }
    }
    m_ams_control->SetExtruder(has_filament, MAIN_EXTRUDER_ID, ams_id, slot_id);
}

//cj_1
void StatusPanel::set_filament_config(std::vector<QDSDevice::Filament>config)
{
    if (m_isInitConfig) {
        return;
    }
    m_filamentConfig = config;
}

// cj_1
void StatusPanel::pause_camera(bool is_without_print)
{
    m_media_play_ctrl->stopMonitor(is_without_print);
}

//cj_3
bool StatusPanel::is_camera_monitoring() const
{
    return m_media_play_ctrl != nullptr && m_media_play_ctrl->IsMonitorPlaying();
}

//cj_1
void StatusPanel::update_AMSSettingData(bool autoRead, bool initDetect, bool autoReload)

{
    m_auto_read_rfid = autoRead;
    m_init_detect = initDetect;
    m_auto_reload_detect = autoReload;
    
}

// cj_1
void StatusPanel::update_fan_speed(AIR_FUN id, int speed)
{
    m_fan_speeds[id] = speed;
}

void StatusPanel::update_print_speed_display_for_qds(int snapped_percent)
{
    wxString text_speed = wxString::Format("%d%%", snapped_percent);
    m_switch_speed->SetLabels(text_speed, text_speed);
    speed_lvl = static_cast<int>(dev_snapped_percent_to_level(snapped_percent));
}

//cj_3
void StatusPanel::update_polar_cooler(bool cooler_on)
{
    if (m_fan_control_popup) {
        m_fan_control_popup->sync_polar_cooler_from_device(cooler_on);
    }
}

void StatusPanel::init_scaled_buttons()
{
    m_project_task_panel->init_scaled_buttons();
    m_bpButton_z_10->SetMinSize(Z_BUTTON_SIZE);
    m_bpButton_z_10->SetCornerRadius(0);
    m_bpButton_z_1->SetMinSize(Z_BUTTON_SIZE);
    m_bpButton_z_1->SetCornerRadius(0);
    m_bpButton_z_down_1->SetMinSize(Z_BUTTON_SIZE);
    m_bpButton_z_down_1->SetCornerRadius(0);
    m_bpButton_z_down_10->SetMinSize(Z_BUTTON_SIZE);
    m_bpButton_z_down_10->SetCornerRadius(0);
    m_bpButton_e_10->SetMinSize(wxSize(FromDIP(40), FromDIP(40)));
    m_bpButton_e_10->SetCornerRadius(FromDIP(12));
    m_bpButton_e_down_10->SetMinSize(wxSize(FromDIP(40), FromDIP(40)));
    m_bpButton_e_down_10->SetCornerRadius(FromDIP(12));
}

void StatusPanel::on_market_scoring(wxCommandEvent &event)
{
    if (obj && obj->is_makeworld_subtask() && obj->rating_info && obj->rating_info->request_successful) { // model is mall model and has rating_id
        BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << ": on_market_scoring";
        if (m_score_data && m_score_data->rating_id == obj->rating_info->rating_id) { // current score data for model is same as mall model
            if (m_score_data->star_count != m_project_task_panel->get_star_count()) m_score_data->star_count = m_project_task_panel->get_star_count();
            ScoreDialog m_score_dlg(this, m_score_data);
            int         ret = m_score_dlg.ShowModal();
            BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << ": old data";

            if (ret == wxID_OK) {
                BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << ": old data is upload";
                m_score_data->rating_id = -1;
                m_project_task_panel->set_star_count_dirty(false);
                if (obj) obj->get_model_mall_result_need_retry = true;
                return;
            }
            if (m_score_data != nullptr) {
                delete m_score_data;
                m_score_data = nullptr;
            }
            m_score_data = new ScoreData(m_score_dlg.get_score_data()); // when user do not submit score, store the data for next opening the score dialog
            m_project_task_panel->set_star_count(m_score_data->star_count);
        } else {
            int         star_count    = m_project_task_panel->get_star_count_dirty() ? m_project_task_panel->get_star_count() : obj->rating_info->start_count;
            bool        success_print = obj->rating_info->success_printed;
            ScoreDialog m_score_dlg(this, obj->get_modeltask()->design_id, obj->get_modeltask()->model_id, obj->get_modeltask()->profile_id, obj->rating_info->rating_id,
                                    success_print, star_count);
            BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << ": new data";

            std::string comment = obj->rating_info->content;
            if (!comment.empty()) { m_score_dlg.set_comment(comment); }

            std::vector<std::string> images_json_array;
            images_json_array = obj->rating_info->image_url_paths;
            if (!images_json_array.empty()) m_score_dlg.set_cloud_bitmap(images_json_array);

            int ret = m_score_dlg.ShowModal();

            if (ret == wxID_OK) {
                BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << ": new data is upload";
                m_score_data->rating_id = -1;
                m_project_task_panel->set_star_count_dirty(false);
                if (obj) obj->get_model_mall_result_need_retry = true;
                return;
            }
            if (m_score_data != nullptr) {
                delete m_score_data;
                m_score_data = nullptr;
            }
            m_score_data = new ScoreData(m_score_dlg.get_score_data());
            m_project_task_panel->set_star_count(m_score_data->star_count);
        }
    }
}

void StatusPanel::on_market_retry(wxCommandEvent &event)
{
    if (obj) {
        obj->get_model_mall_result_need_retry = true;
    } else {
        BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << "retury failed";
    }
}

void StatusPanel::update_partskip_button(MachineObject *obj)
{
    //cj_4
    // Display-only phase: the parts-skip button is always visible. Capability
    // gating on MachineObject::is_support_partskip has been dropped per the
    // new requirement; visibility/clickability is driven solely by the layout.
    auto partskip_button = m_project_task_panel->get_partskip_button();
    if (partskip_button) partskip_button->Show();
}

void StatusPanel::on_subtask_partskip(wxCommandEvent &event)
{
    if (m_partskip_dlg == nullptr) { m_partskip_dlg = new PartSkipDialog(this->GetParent()); }

    //cj_4
    // Fetch the selected QDSDevice to resolve the FRP base URL, the live
    // excluded-objects list, and the current plate index.
    std::string frp_url;
    std::string dev_id;
    std::vector<std::string> excluded_objects;
    int plate_index = 1;
    if (auto qds_mgr = wxGetApp().qdsdevmanager) {
        if (auto qds_dev = qds_mgr->getSelectedDevice()) {
            frp_url = qds_dev->m_frp_url;
            dev_id  = qds_dev->m_id;
            excluded_objects = qds_dev->m_excluded_objects;
            plate_index = qds_dev->m_plate_index;
        }
    }
    m_partskip_dlg->InitSchedule(frp_url, dev_id, excluded_objects, plate_index);
    BOOST_LOG_TRIVIAL(info) << "part skip: initial part skip dialog, frp=" << frp_url
                            << ", dev_id=" << dev_id << ", plate_index=" << plate_index;
    if (m_partskip_dlg->ShowModal() == wxID_OK) {
        int cnt = m_partskip_dlg->GetAllSkippedPartsNum();
        m_project_task_panel->set_part_skipped_count(cnt);
        m_project_task_panel->set_part_skipped_dirty(5);
        BOOST_LOG_TRIVIAL(info) << "part skip: prepare to filter printer dirty data.";
        
        // cj_4 Send exclude object events for each skipped object
        std::vector<std::string> skipped_names = m_partskip_dlg->GetSkippedObjectNames();
        for (const auto &object_name : skipped_names) {
            BOOST_LOG_TRIVIAL(info) << "part skip: sending exclude event for object: " << object_name;
            postEventValueAndEnable(EVTSET_EXCLUDE_PRINT_OBJECT, 1, object_name);
        }
    }
}

void StatusPanel::on_subtask_pause_resume(wxCommandEvent &event)
{
    //cj_1 0 = pause, 1 = resume, 2 = cancel
    int type = 0;
    if (m_project_task_panel->get_pause_resume_button()->GetToolTipText() == _L("Resume")) {
        type = 1;
    }
    postEventValueAndEnable(EVTSET_PRINT_CONTROL, type, "type");
    if (obj) {
        if (obj->can_resume()) {
            BOOST_LOG_TRIVIAL(info) << "monitor: resume current print task dev_id =" << QDTCrossTalk::Crosstalk_DevId(obj->get_dev_id());
            obj->command_task_resume();
        } else {
            BOOST_LOG_TRIVIAL(info) << "monitor: pause current print task dev_id =" << QDTCrossTalk::Crosstalk_DevId(obj->get_dev_id());
            obj->command_task_pause();
        }
    }
}

void StatusPanel::on_subtask_abort(wxCommandEvent &event)
{
    if (abort_dlg == nullptr) {
        abort_dlg = new SecondaryCheckDialog(this->GetParent(), wxID_ANY, _L("Cancel print"));
        abort_dlg->Bind(EVT_SECONDARY_CHECK_CONFIRM, [this](wxCommandEvent &e) {
            //cj_1 0 = pause, 1 = resume, 2 = cancel
            postEventValueAndEnable(EVTSET_PRINT_CONTROL, 2, "type");
            

            if (obj) { 
                BOOST_LOG_TRIVIAL(info) << "monitor: stop current print task dev_id =" << QDTCrossTalk::Crosstalk_DevId(obj->get_dev_id());
                obj->command_task_abort();
            }
        });
    }
    abort_dlg->update_text(_L("Are you sure you want to stop this print?"));
    abort_dlg->m_button_cancel->SetBackgroundColor(abort_dlg->btn_bg_blue);
    abort_dlg->m_button_cancel->SetBorderColor(*wxWHITE);
    abort_dlg->m_button_cancel->SetTextColor(wxColor("#FFFFFE"));
    abort_dlg->m_button_cancel->SetLabel(_L("No"));

    abort_dlg->m_button_ok->SetBackgroundColor(abort_dlg->btn_bg_white);
    abort_dlg->m_button_ok->SetBorderColor(wxColor(38, 46, 48));
    abort_dlg->m_button_ok->SetTextColor(*wxBLACK);
    abort_dlg->m_button_ok->SetLabel(_L("Yes"));

    abort_dlg->on_show();
    abort_dlg->Raise();
}

void StatusPanel::error_info_reset() { m_project_task_panel->error_info_reset(); }

void StatusPanel::on_print_error_clean(wxCommandEvent &event)
{
    //y83
    error_info_reset();
    //skip_print_error = obj->print_error;
    //char buf[32];
    //::sprintf(buf, "%08X", skip_print_error);
    //BOOST_LOG_TRIVIAL(info) << "skip_print_error: " << buf;
    //before_error_code = obj->print_error;
}

void StatusPanel::on_webrequest_state(wxWebRequestEvent &evt)
{
    // BOOST_LOG_TRIVIAL(trace) << "monitor: monitor_panel web request state = " << evt.GetState();
    switch (evt.GetState()) {
    case wxWebRequest::State_Completed: {
    //cj_1
        //if (m_current_print_mode != PrintingTaskType::CALIBRATION ||(m_calib_mode == CalibMode::Calib_Flow_Rate && m_calib_method == CalibrationMethod::CALI_METHOD_MANUAL)) {
            wxImage img(*evt.GetResponse().GetStream());
            img_list.insert(std::make_pair(m_request_url, img));
            wxImage resize_img = img.Scale(m_project_task_panel->get_bitmap_thumbnail()->GetSize().x, m_project_task_panel->get_bitmap_thumbnail()->GetSize().y,
                                           wxIMAGE_QUALITY_HIGH);
            m_project_task_panel->set_thumbnail_img(resize_img, "");
            //cj_1
            //m_project_task_panel->set_brightness_value(get_brightness_value(resize_img));
        //}
        if (obj) {
            m_project_task_panel->set_plate_index(obj->m_plate_index);
        } else {
            m_project_task_panel->set_plate_index(-1);
        }
        task_thumbnail_state = ThumbnailState::TASK_THUMBNAIL;
        break;
    }
    case wxWebRequest::State_Failed:
    case wxWebRequest::State_Cancelled:
    case wxWebRequest::State_Unauthorized: {
        m_project_task_panel->set_thumbnail_img(m_thumbnail_brokenimg.bmp(), m_thumbnail_brokenimg.name());
        m_project_task_panel->set_plate_index(-1);
        task_thumbnail_state = ThumbnailState::BROKEN_IMG;
        break;
    }
    case wxWebRequest::State_Active:
    case wxWebRequest::State_Idle: break;
    default: break;
    }
}

void StatusPanel::refresh_thumbnail_webrequest(wxMouseEvent &event)
{
    if (!obj) return;
    if (task_thumbnail_state != ThumbnailState::BROKEN_IMG) return;

    if (obj->slice_info) {
        m_request_url = wxString(obj->slice_info->thumbnail_url);
        if (!m_request_url.IsEmpty()) {
            web_request = wxWebSession::GetDefault().CreateRequest(this, m_request_url);
            // BOOST_LOG_TRIVIAL(trace) << "monitor: create new webrequest, state = " << web_request.GetState();
            if (web_request.GetState() == wxWebRequest::State_Idle) web_request.Start();
            // BOOST_LOG_TRIVIAL(trace) << "monitor: start new webrequest, state = " << web_request.GetState();
        }
    }
}

bool StatusPanel::is_task_changed(MachineObject *obj)
{
    if (!obj) return false;

    if (last_subtask != obj->subtask_ || last_profile_id != obj->profile_id_ || last_task_id != obj->task_id_) {
        last_subtask            = obj->subtask_;
        last_profile_id         = obj->profile_id_;
        last_task_id            = obj->task_id_;
        request_model_info_flag = false;
        m_project_task_panel->set_star_count_dirty(false);
        return true;
    }
    return false;
}

void StatusPanel::update(MachineObject *obj)
{
    if (!obj || !obj->is_info_ready()) {
        m_nozzle_btn_panel->Disable();
        return;
    }

    // m_project_task_panel->Freeze();
    update_subtask(obj);
    // m_project_task_panel->Thaw();

#if !QDT_RELEASE_TO_PUBLIC
    auto delay1 = std::chrono::duration_cast<std::chrono::milliseconds>(obj->last_utc_time - std::chrono::system_clock::now()).count();
    auto delay2 = std::chrono::duration_cast<std::chrono::milliseconds>(obj->last_push_time - std::chrono::system_clock::now()).count();
    auto delay  = wxString::Format(" %ld/%ld", delay1, delay2);
    m_staticText_timelapse->SetLabel((obj->is_lan_mode_printer() ? "Local Mqtt" : obj->is_tunnel_mqtt ? "Tunnel Mqtt" : "Cloud Mqtt") + delay);
    m_bmToggleBtn_timelapse->Enable(!obj->is_lan_mode_printer());
    m_bmToggleBtn_timelapse->SetValue(obj->is_tunnel_mqtt);
#endif

#if !QDT_RELEASE_TO_PUBLIC
    if (obj->HasRecentCloudMessage() && obj->HasRecentLanMessage()) m_mqtt_source->SetLabel("Cloud+Lan");
    else if (obj->HasRecentCloudMessage()) m_mqtt_source->SetLabel("Cloud");
    else if (obj->HasRecentLanMessage()) m_mqtt_source->SetLabel("Lan");
    else m_mqtt_source->SetLabel("None");
    m_mqtt_source->Show();
#endif

    //m_machine_ctrl_panel->Freeze();
    if (obj->is_in_printing() && !obj->can_resume()) {
        show_printing_status(false, true);
    } else {
        show_printing_status();
    }

    /*STUDIO-12573*/
    if (!obj->GetInfo()->IsFdmMode()) { m_switch_lamp->Enable(false); }

//y76
    //update_temp_ctrl(obj);

    update_misc_ctrl(obj);

    update_ams(obj);
    update_cali(obj);

    update_rack(obj);

    if (obj) {
        // nozzle ui
        // m_button_left_of_extruder->SetSelected();

        // update extrusion calibration
        if (m_extrusion_cali_dlg) {
            m_extrusion_cali_dlg->update_machine_obj(obj);
            m_extrusion_cali_dlg->update();
        }

        // update calibration status
        if (calibration_dlg != nullptr) {
            calibration_dlg->update_machine_obj(obj);
            calibration_dlg->update_cali(obj);
        }

        std::string current_printer_type = obj->printer_type;
        bool        supports_safety      = DevPrinterConfigUtil::support_safety_options(current_printer_type);

        DevConfig *config = obj->GetConfig();

        if (config->SupportFirstLayerInspect() || config->SupportAIMonitor() || obj->GetPrintOptions()->GetDetectionOption(PrintOptionEnum::Buildplate_Mark_Detection)->is_support_detect ||
            obj->GetPrintOptions()->GetDetectionOption(PrintOptionEnum::Auto_Recovery_Detection)->is_support_detect) {
            m_options_btn->Show();
            if (print_options_dlg) {
                print_options_dlg->update_machine_obj(obj);
                print_options_dlg->update_options(obj);
            }
        } else {
            m_options_btn->Hide();
        }

        if (obj->support_door_open_check()) {
            if (supports_safety) {
                m_safety_btn->Show();
                if (safety_options_dlg) {
                    safety_options_dlg->update_machine_obj(obj);
                    safety_options_dlg->update_options(obj);
                }
            } else {
                m_safety_btn->Hide();
            }
        } else {
            m_safety_btn->Hide();
        }

        m_parts_btn->Show();

        if (m_panel_control_title) { m_panel_control_title->Layout(); }

        if (!obj->connection_type().empty()) {
            auto iter_connect_type = m_print_connect_types.find(obj->get_dev_id());
            if (iter_connect_type != m_print_connect_types.end()) {
                if (iter_connect_type->second != obj->connection_type()) {
                    if (iter_connect_type->second == "lan" && obj->connection_type() == "cloud") { m_print_connect_types[obj->get_dev_id()] = obj->connection_type(); }

                    if (iter_connect_type->second == "cloud" && obj->connection_type() == "lan") { m_print_connect_types[obj->get_dev_id()] = obj->connection_type(); }
                }
            }
            m_print_connect_types[obj->get_dev_id()] = obj->connection_type();
        }

        update_error_message();
    }

    update_camera_state(obj);

    // m_machine_ctrl_panel->Thaw();
    Layout();
}

void StatusPanel::show_recenter_dialog()
{
    RecenterDialog dlg(this);
    if (dlg.ShowModal() == wxID_OK) {
        postEventValueAndEnable(EVTSET_RETURN_SAFEHOME, 1, "value");
        if (obj) { obj->GetAxis()->Ctrl_GoHome(); }
    } 
}

//y83
void StatusPanel::update_error_message(std::string qds_error_msg)
{
    if(!qds_error_msg.empty()){
        wxString errormsg = from_u8(qds_error_msg);
        m_project_task_panel->show_error_msg(errormsg);
    }


    if (!obj) return;

    static int last_error = -1;

    if (obj->print_error <= 0) {
        error_info_reset();
        if (m_print_error_dlg) {
            delete m_print_error_dlg;
            m_print_error_dlg = nullptr;
        }
    } else if (obj->print_error != last_error) {
        /* clear old dialog */
        if (m_print_error_dlg) {
            delete m_print_error_dlg;
            m_print_error_dlg = nullptr;
        }

        /* show device error message*/
        m_print_error_dlg  = new DeviceErrorDialog(obj, this);
        wxString error_msg = m_print_error_dlg->show_error_code(obj->print_error);
        BOOST_LOG_TRIVIAL(info) << "print error: device error code = " << obj->print_error;

        /* show error message on task panel */
        if (!error_msg.IsEmpty()) { m_project_task_panel->show_error_msg(error_msg); }
    }

    last_error = obj->print_error;
}

void StatusPanel::show_printing_status(bool ctrl_area, bool temp_area)
{
    //cj_3
    m_monitor_misc_temp_area = temp_area;
    if (!ctrl_area) {
        m_bpButton_xy->Enable(false);
        m_bpButton_z_10->Enable(false);
        m_bpButton_z_1->Enable(false);
        m_bpButton_z_down_1->Enable(false);
        m_bpButton_z_down_10->Enable(false);
        m_bpButton_e_10->Enable(false);
        m_bpButton_e_down_10->Enable(false);

        m_bpButton_z_10->SetIcon("monitor_bed_up_disable");
        m_bpButton_z_1->SetIcon("monitor_bed_up_disable");
        m_bpButton_z_down_1->SetIcon("monitor_bed_down_disable");
        m_bpButton_z_down_10->SetIcon("monitor_bed_down_disable");
        m_bpButton_e_10->SetIcon("monitor_extruder_up_disable");
        m_bpButton_e_down_10->SetIcon("monitor_extrduer_down_disable");

        m_staticText_z_tip->SetForegroundColour(DISCONNECT_TEXT_COL);
        m_extruder_label->SetForegroundColour(DISCONNECT_TEXT_COL);
    } else {
        m_bpButton_xy->Enable();
        m_bpButton_z_10->Enable();
        m_bpButton_z_1->Enable();
        m_bpButton_z_down_1->Enable();
        m_bpButton_z_down_10->Enable();
        m_bpButton_e_10->Enable();
        m_bpButton_e_down_10->Enable();

        m_bpButton_z_10->SetIcon("monitor_bed_up");
        m_bpButton_z_1->SetIcon("monitor_bed_up");
        m_bpButton_z_down_1->SetIcon("monitor_bed_down");
        m_bpButton_z_down_10->SetIcon("monitor_bed_down");
        m_bpButton_e_10->SetIcon("monitor_extruder_up");
        m_bpButton_e_down_10->SetIcon("monitor_extrduer_down");

        m_staticText_z_tip->SetForegroundColour(TEXT_LIGHT_FONT_COL);
        m_extruder_label->SetForegroundColour(TEXT_LIGHT_FONT_COL);
    }

    if (!temp_area) {
        m_tempCtrl_nozzle->Enable(false);
        m_tempCtrl_nozzle_deputy->Enable(false);
        m_tempCtrl_bed->Enable(false);
        m_tempCtrl_chamber->Enable(false);
        m_switch_speed->Enable(false);
        m_switch_speed->SetValue(false);
        m_switch_lamp->Enable(false);
        /*m_switch_nozzle_fan->Enable(false);
        m_switch_printing_fan->Enable(false);
        m_switch_cham_fan->Enable(false);*/
        m_switch_fan->Enable(false);
    } else {
        m_tempCtrl_nozzle->Enable();
        m_tempCtrl_nozzle_deputy->Enable();
        m_tempCtrl_bed->Enable();
        m_tempCtrl_chamber->Enable();
        m_switch_speed->Enable();
        m_switch_speed->SetValue(true);
        m_switch_lamp->Enable();
        /*m_switch_nozzle_fan->Enable();
        m_switch_printing_fan->Enable();
        m_switch_cham_fan->Enable();*/
        m_switch_fan->Enable();
    }
}

//y76
void StatusPanel::update_temp_ctrl(std::shared_ptr<QDSDevice> obj)
{
    if (!obj) return;
    // std::cout << "statusPanel" << std::endl; 
    // DevBed* bed = obj->GetBed();
    int bed_cur_temp = std::stoi(obj->m_bed_temperature);
    int bed_target_temp = std::stoi(obj->m_target_bed);
    // m_tempCtrl_bed->SetCurrTemp((int) bed_cur_temp);

    // auto limit = obj->get_bed_temperature_limit();
    // if (obj->bed_temp_range.size() > 1) {
    //     limit = obj->bed_temp_range[1];
    // }
    // m_tempCtrl_bed->SetMaxTemp(limit);

    // if (obj->nozzle_temp_range.size() >= 2) {
    //     m_tempCtrl_nozzle->SetMinTemp(obj->nozzle_temp_range[0]);
    //     m_tempCtrl_nozzle->SetMaxTemp(obj->nozzle_temp_range[1]);

    //     m_tempCtrl_nozzle_deputy->SetMinTemp(obj->nozzle_temp_range[0]);
    //     m_tempCtrl_nozzle_deputy->SetMaxTemp(obj->nozzle_temp_range[1]);
    // }

    // update temprature if not input temp target
    if (m_temp_bed_timeout > 0) {
        m_temp_bed_timeout--;
    } else {
        if (!bed_temp_input) { m_tempCtrl_bed->SetTagTemp((int) bed_target_temp); }
    }

    if ((bed_target_temp - bed_cur_temp) >= TEMP_THRESHOLD_VAL) {
        m_tempCtrl_bed->SetIconActive();
    } else {
        m_tempCtrl_bed->SetIconNormal();
    }
    
    // bool to_update_layout = false;
    // int nozzle_num = obj->GetExtderSystem()->GetTotalExtderCount();
    // if (nozzle_num == 1)
    // {
    //     m_tempCtrl_nozzle->SetCurrTemp(obj->GetExtderSystem()->GetNozzleTempCurrent(MAIN_EXTRUDER_ID));
    //     m_tempCtrl_nozzle->SetCurrType(TEMP_OF_NORMAL_TYPE);

    //     m_tempCtrl_nozzle_deputy->SetCurrType(TEMP_OF_NORMAL_TYPE);
    //     m_tempCtrl_nozzle_deputy->SetLabel(TEMP_BLANK_STR);
    //     m_tempCtrl_nozzle_deputy->Hide();

    //     if (m_tempCtrl_nozzle->GetMinSize() != TEMP_CTRL_MIN_SIZE_ALIGN_ONE_ICON)
    //     {
    //         to_update_layout = true;
    //         m_tempCtrl_nozzle->SetMinSize(TEMP_CTRL_MIN_SIZE_ALIGN_ONE_ICON);
    //     }
    // }
    // else if (nozzle_num == 2)
    // {
    //     m_tempCtrl_nozzle->SetCurrType(TEMP_OF_MAIN_NOZZLE_TYPE);
    //     m_tempCtrl_nozzle->SetCurrTemp(obj->GetExtderSystem()->GetNozzleTempCurrent(MAIN_EXTRUDER_ID));
    //     m_tempCtrl_nozzle->Show();

    //     m_tempCtrl_nozzle_deputy->SetCurrType(TEMP_OF_DEPUTY_NOZZLE_TYPE);
    //     m_tempCtrl_nozzle_deputy->SetCurrTemp(obj->GetExtderSystem()->GetNozzleTempCurrent(DEPUTY_EXTRUDER_ID));
    //     m_tempCtrl_nozzle_deputy->Show();

    //     if (m_tempCtrl_nozzle->GetMinSize() != TEMP_CTRL_MIN_SIZE_ALIGN_TWO_ICON)
    //     {
    //         to_update_layout = true;
    //         m_tempCtrl_nozzle->SetMinSize(TEMP_CTRL_MIN_SIZE_ALIGN_TWO_ICON);
    //     }
    // }

    // if (m_temp_nozzle_timeout > 0) {
    //     m_temp_nozzle_timeout--;
    // } else {
    //     if (!nozzle_temp_input) {
    //         auto main_extder = obj->GetExtderSystem()->GetExtderById(MAIN_EXTRUDER_ID);
    //         if (main_extder)
    //         {
    //             m_tempCtrl_nozzle->SetTagTemp(main_extder->GetTargetTemp());
    //             m_tempCtrl_nozzle->SetCurrTemp((int)main_extder->GetCurrentTemp());
    //             if (main_extder->GetTargetTemp() - main_extder->GetCurrentTemp() > TEMP_THRESHOLD_VAL)
    //             {
    //                 m_tempCtrl_nozzle->SetIconActive();
    //             }
    //             else
    //             {
    //                 m_tempCtrl_nozzle->SetIconNormal();
    //             }
    //         }
    //     }
    // }

    int nozzle_cur_temp = std::stoi(obj->m_extruder_temperature);
    int nozzle_target_temp = std::stoi(obj->m_target_extruder);
    if ((nozzle_target_temp - nozzle_cur_temp) > TEMP_THRESHOLD_VAL)
    {
        m_tempCtrl_nozzle->SetIconActive();
    }
    else
    {
        m_tempCtrl_nozzle->SetIconNormal();
    }

    // if (m_temp_nozzle_deputy_timeout > 0) {
    //     m_temp_nozzle_deputy_timeout--;
    // }
    // else {
    //     if (!nozzle_temp_input && nozzle_num >= 2) {
    //         auto deputy_extder = obj->GetExtderSystem()->GetExtderById(DEPUTY_EXTRUDER_ID);
    //         if (deputy_extder)
    //         {
    //             m_tempCtrl_nozzle_deputy->SetTagTemp(deputy_extder->GetTargetTemp());
    //             m_tempCtrl_nozzle_deputy->SetCurrTemp((int)deputy_extder->GetCurrentTemp());
    //             if (deputy_extder->GetTargetTemp() - deputy_extder->GetCurrentTemp() > TEMP_THRESHOLD_VAL)
    //             {
    //                 m_tempCtrl_nozzle_deputy->SetIconActive();
    //             }
    //             else
    //             {
    //                 m_tempCtrl_nozzle_deputy->SetIconNormal();
    //             }
    //         }
    //     }
    // }

    // // support current temp for chamber
    // if (obj->get_printer_series() == PrinterSeries::SERIES_X1)
    // {
    //     m_tempCtrl_chamber->SetCurrTemp(obj->chamber_temp);
    // }
    // else
    // {
    //     m_tempCtrl_chamber->SetCurrTemp(TEMP_BLANK_STR);
    // }

    // // support edit chamber temp
    // DevConfig* config = obj->GetConfig();
    // if (config->SupportChamberEdit())
    // {
    //     m_tempCtrl_chamber->SetReadOnly(false);
    //     m_tempCtrl_chamber->Enable();
    //     m_tempCtrl_chamber->SetMinTemp(config->GetChamberTempEditMin());
    //     m_tempCtrl_chamber->SetMaxTemp(config->GetChamberTempEditMax());
    //     m_tempCtrl_chamber->AddTemp(0); // zero is default temp
    //     wxCursor cursor(wxCURSOR_IBEAM);
    //     m_tempCtrl_chamber->GetTextCtrl()->SetCursor(cursor);

    //     if (m_temp_chamber_timeout > 0)
    //     {
    //         m_temp_chamber_timeout--;
    //     }
    //     else
    //     {
    //         /*update temprature if not input temp target*/
    //         if (!cham_temp_input) { m_tempCtrl_chamber->SetTagTemp(obj->chamber_temp_target); }
    //     }
    // }
    // else
    // {
    //     m_tempCtrl_chamber->SetReadOnly(true);
    //     m_tempCtrl_chamber->SetTagTemp(TEMP_BLANK_STR);

    //     wxCursor cursor(wxCURSOR_ARROW);
    //     m_tempCtrl_chamber->GetTextCtrl()->SetCursor(cursor);
    // }

    // if ((obj->chamber_temp_target - obj->chamber_temp) >= TEMP_THRESHOLD_VAL) {
    //     m_tempCtrl_chamber->SetIconActive();
    // }
    // else {
    //     m_tempCtrl_chamber->SetIconNormal();
    // }

    int chamber_cur_temp = std::stoi(obj->m_chamber_temperature);
    int chamber_target_temp = std::stoi(obj->m_target_chamber);
    if ((chamber_target_temp - chamber_cur_temp) > TEMP_THRESHOLD_VAL)
    {
        m_tempCtrl_chamber->SetIconActive();
    }
    else
    {
        m_tempCtrl_chamber->SetIconNormal();
    }

    // if (to_update_layout)
    // {
    //     this->Layout();
    // }
}

//cj_2
void StatusPanel::update_extruder_filament(bool hasFilament)
{
    m_extruder_filament = hasFilament;
    ExtruderState state;
    state = hasFilament ? ExtruderState::FILLED_LOAD : ExtruderState::EMPTY_LOAD;
    m_extruderImage[0]->update(state);
}

void StatusPanel::update_AMS_temp(int amsId, int temp)
{
    m_ams_control->updateAmsTemp(amsId, temp);
}

void StatusPanel::update_AMS_humidity(int amsId, int humidity)
{
    m_ams_control->updateAmsHumidity(amsId, humidity);

}

//cj_3
void StatusPanel::request_refresh_file_lists()
{
    sync_model_file_toolbar(0);

    QDSDeviceManager* mgr = wxGetApp().qdsdevmanager;
    if (mgr == nullptr) {
        return;
    }
    auto dev = mgr->getSelectedDevice();
    if (!dev) {
        return;
    }

    //y84
    dev->m_fresh_file_info            = true;
    dev->m_fresh_timelapse_file_info  = true;

    mgr->getFileInfo(dev->m_id);
}

//cj_3
void StatusPanel::clear_model_items_only()
{
    if (m_model_panel) {
        m_model_panel->ClearAll();
    }
    clear_timelapse_file_list();
    Layout();
}

//cj_2
void StatusPanel::clear_model_item()
{
    clear_model_items_only();
    //y78
    tabSiwtch(m_control_tab, m_control_panel);
    Layout();
}

//y83
void StatusPanel::add_model_item(std::string modelName, std::string weight, std::string preTime, std::string imgPath, int imgSize, std::string file_path, std::vector<uint8_t> p2p_png)
{
	//cj_3
	wxBitmap sampleImage = ScalableBitmap(this, "monitor_placeholder", 18).bmp();
	m_model_panel->AddItem(from_u8(modelName), sampleImage, std::atoi(weight.c_str()), preTime, file_path);
    //cj_5 Per-row Refresh moved to flush_model_batch() for batch loads.

    //y84
    if (!p2p_png.empty()) {
        BOOST_LOG_TRIVIAL(error) << "add_model_item: use P2P thumbnail for "
                                 << modelName << " (" << p2p_png.size() << " bytes)";
        refreshThumbnailItem(modelName, p2p_png);
        return;
    }

    if(imgPath.empty()) {
        BOOST_LOG_TRIVIAL(error) << "add_model_item: NO thumbnail source (imgPath empty, no P2P data) for "
                                 << modelName;
        return;
    }

    BOOST_LOG_TRIVIAL(error) << "add_model_item: no P2P thumbnail, fallback to URL download for "
                             << modelName << " url=" << imgPath;

    const std::string file_name = modelName;
    DownloadManager::getInstance().downloadThumbnail(
        UrlEncodeForFilename(imgPath),
        file_name,
        [this](ThumbnailResult result) {
            if (!result.success) {
                BOOST_LOG_TRIVIAL(error) << "add_model_item: URL thumbnail FAILED url="
                                         << result.url << " err=" << result.error_msg;
                return;
            }
            this->refreshThumbnailItem(result.file_name, result.png_data);
            this->flushThumbnailUpdates();
        }
    );
}

void StatusPanel::freeze_model_list()
{
    //cj_5 Prevent wxBoxSizer from recalculating layout on every Add.
    if (m_model_panel) {
        m_model_panel->Freeze();
    }
}

void StatusPanel::flush_model_batch()
{
    if (m_model_panel) {
        m_model_panel->Thaw();
        m_model_panel->FlushBatchAdd();
        //y84
        m_model_panel->hide_state_panel();
        m_model_panel->Refresh();
    }
}

//y84
void StatusPanel::show_model_file_list_error()
{
    if (m_model_panel) {
        m_model_panel->show_load_failed_state();
    }
    Layout();
}

void StatusPanel::show_timelapse_file_list_error()
{
    if (m_timelapse_host && m_timelapse_host->GetFileList()) {
        m_timelapse_host->GetFileList()->show_load_failed_state();
    }
    Layout();
}
//y84

void StatusPanel::freeze_timelapse_list()
{
    if (m_timelapse_host && m_timelapse_host->GetFileList()) {
        m_timelapse_host->GetFileList()->Freeze();
    }
}

void StatusPanel::flush_timelapse_batch()
{
    if (m_timelapse_host && m_timelapse_host->GetFileList()) {
        m_timelapse_host->GetFileList()->Thaw();
        m_timelapse_host->GetFileList()->FlushBatchAdd();
    }
}

void StatusPanel::refreshThumbnailItem(const std::string& file_name,
                                       const std::vector<uint8_t>& png_data)
{
    BOOST_LOG_TRIVIAL(trace) << "[P2P_THUMB] refreshThumbnailItem: name=" << file_name
                             << " png_bytes=" << png_data.size();
    if (m_model_panel == nullptr || png_data.empty())
        return;

    wxMemoryInputStream stream(png_data.data(), png_data.size());
    wxImage image(stream, wxBITMAP_TYPE_PNG);
    if (!image.IsOk()) {
        //y84
        BOOST_LOG_TRIVIAL(error) << "[y98] refreshThumbnailItem: PNG decode failed for "
                                 << file_name << " (" << png_data.size() << " bytes)";
        return;
    }

    //cj_3
    const double max_thumb_px = static_cast<double>(FromDIP(18));
    double scaleX = max_thumb_px / image.GetWidth();
    double scaleY = max_thumb_px / image.GetHeight();
    double scale  = std::min(scaleX, scaleY);

    wxImage resizedImage = image.Scale(
        (int)(image.GetWidth() * scale),
        (int)(image.GetHeight() * scale),
        wxIMAGE_QUALITY_HIGH);

    m_model_panel->UpdateItemThumbnail(from_u8(file_name), wxBitmap(resizedImage));
    BOOST_LOG_TRIVIAL(trace) << "[P2P_THUMB] refreshThumbnailItem OK: name=" << file_name;
}

//y84
void StatusPanel::refreshTimelapseThumbnailItem(const std::string& file_name,
                                                const std::vector<uint8_t>& jpg_data)
{
    BOOST_LOG_TRIVIAL(trace) << "[P2P_THUMB] refreshTimelapseThumbnailItem: name=" << file_name
                             << " jpg_bytes=" << jpg_data.size();
    if (m_timelapse_host == nullptr || m_timelapse_host->GetFileList() == nullptr || jpg_data.empty())
        return;

    wxMemoryInputStream stream(jpg_data.data(), jpg_data.size());
    wxImage image(stream, wxBITMAP_TYPE_JPEG);
    if (!image.IsOk()) {
        BOOST_LOG_TRIVIAL(error) << "[y86-opt2] refreshTimelapseThumbnailItem: JPEG decode failed for "
                                 << file_name << " (" << jpg_data.size() << " bytes)";
        return;
    }

    const int thumb_px = FromDIP(18);
    wxImage resized = image.Scale(thumb_px, thumb_px, wxIMAGE_QUALITY_HIGH);
    m_timelapse_host->GetFileList()->UpdateItemThumbnail(from_u8(file_name), wxBitmap(resized));
    //cj_6 per-item Refresh() removed; caller flushes once via flushThumbnailUpdates()
    BOOST_LOG_TRIVIAL(trace) << "[P2P_THUMB] refreshTimelapseThumbnailItem OK: name=" << file_name;
}

//cj_6 Single batched refresh for thumbnail updates; call once after a batch of
// refreshThumbnailItem/refreshTimelapseThumbnailItem to avoid O(N²) per-item Repaint.
void StatusPanel::flushThumbnailUpdates()
{
    if (m_model_panel)
        m_model_panel->Refresh();
    if (m_timelapse_host && m_timelapse_host->GetFileList())
        m_timelapse_host->GetFileList()->Refresh();
}

void StatusPanel::update_misc_ctrl(MachineObject *obj)
{
    auto get_extder_shown_state = [](bool ext_has_filament) -> ExtruderState {
        // no data to distinguish ExtruderState::UNLOAD or LOAD, use LOAD png as default
        return ext_has_filament ? ExtruderState::FILLED_LOAD : ExtruderState::EMPTY_LOAD;
    };

    if (!obj) return;

    /*extder*/
    auto extder_system = obj->GetExtderSystem();
    m_nozzle_num       = extder_system->GetTotalExtderCount();
    int select_index   = m_nozzle_num - 1;

    if (m_nozzle_num >= 2) {
        m_extruder_book->SetSelection(m_nozzle_num);

        /*style*/
        m_nozzle_btn_panel->SetLabels(
            _L(DevPrinterConfigUtil::get_toolhead_display_name(obj->printer_type, DEPUTY_EXTRUDER_ID, ToolHeadComponent::Extruder, ToolHeadNameCase::TitleCase, true)),
            _L(DevPrinterConfigUtil::get_toolhead_display_name(obj->printer_type, MAIN_EXTRUDER_ID, ToolHeadComponent::Extruder, ToolHeadNameCase::TitleCase, true)));
        m_nozzle_btn_panel->Show();
        m_extruderImage[select_index]->setExtruderCount(m_nozzle_num);

        if (obj->GetExtderSystem()->GetTotalExtderSize() > 1) {
            m_extruderImage[select_index]->update(get_extder_shown_state(obj->GetExtderSystem()->HasFilamentInExt(0)),
                                                  get_extder_shown_state(obj->GetExtderSystem()->HasFilamentInExt(1)));
        }

        /*current*/
        /*update when extder position changed or the machine changed*/
        if (obj->GetExtderSystem()->GetCurrentExtderId() == 0xf) {
            m_extruderImage[select_index]->setExtruderUsed("");
            m_nozzle_btn_panel->updateState("");
        } else if (obj->GetExtderSystem()->GetCurrentExtderId() == MAIN_EXTRUDER_ID) {
            m_extruderImage[select_index]->setExtruderUsed("right");
            m_nozzle_btn_panel->updateState("right");
        } else if (obj->GetExtderSystem()->GetCurrentExtderId() == DEPUTY_EXTRUDER_ID) {
            m_extruderImage[select_index]->setExtruderUsed("left");
            m_nozzle_btn_panel->updateState("left");
        }

        m_nozzle_btn_panel->SetClientData(obj);

        /*enable status*/
        /* Can do switch while printing pause STUDIO-9789*/
        if ((obj->is_in_printing() && !obj->is_in_printing_pause()) || obj->ams_status_main == AMS_STATUS_MAIN_FILAMENT_CHANGE ||
            obj->targ_nozzle_id_from_pc != INVALID_EXTRUDER_ID) {
            m_nozzle_btn_panel->Disable();
        } else {
            m_nozzle_btn_panel->Enable();
        }
    } else {
        m_nozzle_btn_panel->Hide();
        m_extruder_book->SetSelection(m_nozzle_num);
        m_extruderImage[select_index]->setExtruderCount(m_nozzle_num);

        if (extder_system->GetTotalExtderSize() > 0) {
            ExtruderState shown_state = get_extder_shown_state(extder_system->HasFilamentInExt(0));
            m_extruderImage[select_index]->update(shown_state);
        }
    }

    /*switch extder*/
    m_extruder_switching_status->updateBy(obj);
    m_extruder_label->Show(!m_extruder_switching_status->has_content_shown()); /*hide the label if there are shown infos from m_extruder_switching_status*/

    /*other*/
    if (obj->GetAxis()->IsArchCoreXY()) {
        m_staticText_z_tip->SetLabel(_L("Bed"));
    } else {
        m_staticText_z_tip->SetLabel("Z");
    }

    // update extruder icon
    update_extruder_status(obj);

    if (obj->GetInfo()->IsFdmMode()) {
        if (!m_fan_panel->IsShown()) m_fan_panel->Show();
        bool is_suppt_part_fun = true;
        bool is_suppt_aux_fun  = obj->GetFan()->GetSupportAuxFanData();
        bool is_suppt_cham_fun = obj->GetFan()->GetSupportChamberFan();
        if (m_fan_control_popup) { m_fan_control_popup->update_fan_data(obj); }
    } else {
        if (m_fan_panel->IsShown()) { m_fan_panel->Hide(); }
        if (m_fan_control_popup && m_fan_control_popup->IsShown()) m_fan_control_popup->Hide();
    }

    obj->is_series_o() ? m_switch_fan->UseTextAirCondition() : m_switch_fan->UseTextFan();

    // update cham fan

    /*other*/
    bool light_on = obj->GetLamp()->IsChamberLightOn();
    // BOOST_LOG_TRIVIAL(trace) << "light: " << light_on ? "on" : "off";
    if (m_switch_lamp_timeout > 0)
        m_switch_lamp_timeout--;
    else {
        m_switch_lamp->SetValue(light_on);
        /*wxString label = light_on ? "On" : "Off";
        m_switch_lamp->SetLabels(label, label);*/
    }

    if (speed_lvl_timeout > 0)
        speed_lvl_timeout--;
    else {
        // update speed: main button shows device-reported snapped percent; EVTSET_PRINT_SPEED uses 50/100/124/166
        this->speed_lvl     = obj->GetPrintingSpeedLevel();
        wxString text_speed = wxString::Format("%d%%", obj->printing_speed_mag);
        m_switch_speed->SetLabels(text_speed, text_speed);
    }
    //cj_3
    if (m_monitor_misc_temp_area && m_switch_speed) {
        m_allow_print_speed_control = obj->is_in_printing();
        m_switch_speed->Enable();
        m_switch_speed->SetValue(true);
    }
}

void StatusPanel::update_extruder_status(MachineObject *obj)
{
    if (!obj) return;
}

void StatusPanel::update_ams(MachineObject *obj)
{
    // update obj in sub dlg
    if (m_ams_setting_dlg && m_ams_setting_dlg->IsShown()) { m_ams_setting_dlg->UpdateByObj(obj); }
    if (m_filament_setting_dlg) {
        m_filament_setting_dlg->obj = obj;
        if (m_filament_setting_dlg->IsShown()) {
            m_filament_setting_dlg->TryRefreshPAProfiles();
        }
    }

    if (obj && obj->GetCalib()->IsVersionExpired() && obj->is_security_control_ready()) {
        obj->GetCalib()->SyncCalibVersion();

        PACalibExtruderInfo cali_info;
        cali_info.nozzle_diameter        = obj->GetExtderSystem()->GetNozzleDiameter(0);
        cali_info.use_extruder_id        = false;
        cali_info.use_nozzle_volume_type = false;
        CalibUtils::emit_get_PA_calib_infos(cali_info);

        BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << " calibration: sync calib version for device " << QDTCrossTalk::Crosstalk_DevName(obj->get_dev_name());
    } else if (obj) {
        BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << " calibration: not sync calib version, IsVersionExpired=" << obj->GetCalib()->IsVersionExpired() << " is_security_control_ready=" << obj->is_security_control_ready();
    }

    if (obj && obj->is_security_control_ready()) { obj->check_ams_filament_valid(); }

    DevAmsType ams_mode = DevAmsType::AMS;
    if ((obj->is_enable_np || obj->is_enable_ams_np) && obj->GetFilaSystem()->GetAmsList().size() > 0) {
        ams_mode = obj->GetFilaSystem()->GetAmsList().begin()->second->GetAmsType();
    } else if (obj->get_printer_ams_type() == "f1") {
        ams_mode = DevAmsType::AMS_LITE; // STUDIO-14066
    }

    if (!obj || !obj->is_connected()) {
        last_tray_exist_bits  = -1;
        last_ams_exist_bits   = -1;
        last_tray_is_qdt_bits = -1;
        last_read_done_bits   = -1;
        last_reading_bits     = -1;
        last_ams_version      = -1;
        // BOOST_LOG_TRIVIAL(trace) << "machine object" << QDTCrossTalk::Crosstalk_DevName(obj->get_dev_name()) << " was disconnected, set show_ams_group is false";

        m_ams_control->SetAmsModel(DevAmsType::EXT_SPOOL, ams_mode);
        show_ams_group(false);
        show_filament_load_group(false);
        m_ams_control->show_auto_refill(false);
    } else {
        m_ams_control->SetAmsModel(ams_mode, ams_mode);
        m_filament_step->SetAmsModel(ams_mode, ams_mode);
        show_ams_group(true);
        // show_filament_load_group(true);

        if (obj->GetFilaSystem()->GetAmsList().empty() || obj->ams_exist_bits == 0) {
            m_ams_control->show_auto_refill(false);
        } else {
            m_ams_control->show_auto_refill(true);
        }
    }

    if (m_filament_setting_dlg) m_filament_setting_dlg->update();

    std::vector<AMSinfo> ams_info;
    const auto          &ams_list = obj->GetFilaSystem()->GetAmsList();
    for (auto ams = ams_list.begin(); ams != ams_list.end(); ams++) {
        AMSinfo info;
        info.ams_id = ams->first;
        if (ams->second->IsExist() && info.parse_ams_info(obj, ams->second, obj->GetFilaSystem()->IsDetectRemainEnabled(), obj->is_support_ams_humidity)) {
            ams_info.push_back(info);
        }
    }

    std::vector<AMSinfo> ext_info;
    ext_info.clear();
    for (auto slot : obj->vt_slot) {
        AMSinfo info;
        info.parse_ext_info(obj, slot);
        if (ams_mode == DevAmsType::AMS_LITE) info.ext_type = AMSModelOriginType::LITE_EXT;
        ext_info.push_back(info);
    }

    // must select a current can
    m_ams_control->UpdateAms(obj->get_printer_series_str(), obj->printer_type, ams_info, ext_info, *obj->GetExtderSystem(), obj->get_dev_id(), obj, false);
    m_ams_control->UpdateAmsDryControl(obj);

    last_tray_exist_bits  = obj->tray_exist_bits;
    last_ams_exist_bits   = obj->ams_exist_bits;
    last_tray_is_qdt_bits = obj->tray_is_qdt_bits;
    last_read_done_bits   = obj->tray_read_done_bits;
    last_reading_bits     = obj->tray_reading_bits;
    last_ams_version      = obj->ams_version;

    /*right*/
    if (auto ext = obj->GetExtderSystem()->GetExtderById(MAIN_EXTRUDER_ID); ext.has_value()) {
        if (ext->HasFilamentInExt()) {
            m_ams_control->SetAmsStep(ext->GetSlotNow().ams_id, ext->GetSlotNow().slot_id, MAIN_EXTRUDER_ID,
                                      AMSPassRoadType::AMS_ROAD_TYPE_LOAD, AMSPassRoadSTEP::AMS_ROAD_STEP_COMBO_LOAD_STEP2);
        } else {
            m_ams_control->SetAmsStep(ext->GetSlotNow().ams_id, ext->GetSlotNow().slot_id, MAIN_EXTRUDER_ID,
                                      AMSPassRoadType::AMS_ROAD_TYPE_UNLOAD, AMSPassRoadSTEP::AMS_ROAD_STEP_NONE);
        }

        m_ams_control->SetExtruder(ext->HasFilamentInExt(), MAIN_EXTRUDER_ID, ext->GetSlotNow().ams_id, ext->GetSlotNow().slot_id);
    }

    /*left*/
    if(auto ext = obj->GetExtderSystem()->GetExtderById(DEPUTY_EXTRUDER_ID); ext.has_value()){
        if (ext->HasFilamentInExt()) {
            m_ams_control->SetAmsStep(ext->GetSlotNow().ams_id, ext->GetSlotNow().slot_id, DEPUTY_EXTRUDER_ID,
                                      AMSPassRoadType::AMS_ROAD_TYPE_LOAD, AMSPassRoadSTEP::AMS_ROAD_STEP_COMBO_LOAD_STEP2);
        } else {
            m_ams_control->SetAmsStep(ext->GetSlotNow().ams_id, ext->GetSlotNow().slot_id, DEPUTY_EXTRUDER_ID,
                                      AMSPassRoadType::AMS_ROAD_TYPE_UNLOAD, AMSPassRoadSTEP::AMS_ROAD_STEP_NONE);
        }

        m_ams_control->SetExtruder(ext->HasFilamentInExt(), DEPUTY_EXTRUDER_ID, ext->GetSlotNow().ams_id, ext->GetSlotNow().slot_id);
    }

    update_filament_loading_panel(obj);

    const auto &amslist = obj->GetFilaSystem()->GetAmsList();
    for (auto ams_it = amslist.begin(); ams_it != amslist.end(); ams_it++) {
        std::string ams_id = ams_it->first;
        try {
            int ams_id_int = atoi(ams_id.c_str());
            for (auto tray_it = ams_it->second->GetTrays().begin(); tray_it != ams_it->second->GetTrays().end(); tray_it++) {
                std::string tray_id     = tray_it->first;
                int         tray_id_int = atoi(tray_id.c_str());
                // new protocol
                if (ams_id_int < 128) {
                    if ((ams_it->second->GetAmsType() == DevAmsType::AMS_LITE && ams_it->second->IsAmsLiteMixed()) && ((obj->tray_reading_bits & (1 << (24 + tray_id_int))) == 0)) {
                        m_ams_control->StopRridLoading(ams_id, tray_id);
                    } else if ((obj->tray_reading_bits & (1 << (ams_id_int * 4 + tray_id_int))) == 0) {
                        m_ams_control->StopRridLoading(ams_id, tray_id);
                    } else {
                        m_ams_control->PlayRridLoading(ams_id, tray_id);
                    }
                } else {
                    int check_flag = (1 << (16 + ams_id_int - 128));
                    if ((obj->tray_reading_bits & check_flag) != 0) {
                        m_ams_control->PlayRridLoading(ams_id, tray_id);
                    } else {
                        m_ams_control->StopRridLoading(ams_id, tray_id);
                    }
                }
            }
        } catch (...) {}
    }

    const std::string& curr_ams_id = m_ams_control->GetCurentAms();
    const std::string& curr_can_id = m_ams_control->GetCurrentCan(curr_ams_id);
    update_ams_control_state(curr_ams_id, curr_can_id);
}

void sGetSwitchInfo(MachineObject* obj,
                    const std::string& ams_id,
                    const std::string& slot_id,
                    wxString& load_error_info,
                    wxString& unload_error_info)
{

    load_error_info.clear();
    unload_error_info.clear();

    if (!obj) {
        load_error_info = "Please select a printer";
        unload_error_info = "Please select a printer";
        return;
    }

    if (obj->is_in_printing() && !obj->can_resume()) {
        const auto& err_info = _L("The printer is busy on other print job");
        load_error_info = err_info;
        unload_error_info = err_info;
        return;
    }

    if (obj->can_resume() && !devPrinterUtil::IsVirtualSlot(ams_id)) {
        const auto& err_info = _L("When printing is paused, filament loading and unloading are only supported for external slots.");
        load_error_info = err_info;
        unload_error_info = err_info;
        return;
    }

    bool in_switch_filament = false;
    if (obj->is_enable_np && obj->GetExtderSystem()->IsBusyLoading()) {
        in_switch_filament = true;
    } else if (obj->ams_status_main == AMS_STATUS_MAIN_FILAMENT_CHANGE) {
        in_switch_filament = true;
    }

    if (in_switch_filament) {
        const auto& err_info = _L("Current extruder is busy changing filament");
        load_error_info = err_info;
        unload_error_info = err_info;
        return;
    }

    auto tray_item = obj->get_tray(ams_id, slot_id);
    if (!tray_item) {
        const auto& err_info = _L("Choose an AMS slot then press \"Load\" or \"Unload\" button to automatically load or unload filaments.");
        load_error_info = err_info;
        unload_error_info = err_info;
        return;
    }

    if (obj->GetFilaSwitch()->IsInstalled()) {
        if (devPrinterUtil::IsVirtualSlot(ams_id)) {
            const auto& err_info = _L("\"Load\" or \"Unload\" is not supported for external spool while using Filament Track Switch.");
            load_error_info = err_info;
            unload_error_info = err_info;
            return;
        }

        if (!obj->GetFilaSwitch()->IsReady()) {
            const auto& err_info = _L("The Filament Track Switch has not been setup. Please setup on printer.");
            load_error_info = err_info;
            unload_error_info = err_info;
            return;
        }
    }

    for (auto ext : obj->GetExtderSystem()->GetExtruders()) {
        if (obj->GetFilaSwitch()->IsInstalled()) {
            continue;
        }
        if (ext.GetSlotNow().ams_id == ams_id && ext.GetSlotNow().slot_id == slot_id && ext.HasFilamentInExt()) {
            load_error_info = _L("Current slot has alread been loaded");
        }
    }
    if (!devPrinterUtil::IsVirtualSlot(ams_id) && !tray_item->is_exists) {
        load_error_info = _L("The selected slot is empty.");
    }

    auto ams_item = obj->GetFilaSystem()->GetAmsById(ams_id);
    if (ams_item) {
        if (auto extder_id_opt = ams_item->GetCurrentExtruderId(); extder_id_opt.has_value()) {
            auto extder = obj->GetExtderSystem()->GetExtderById(extder_id_opt.value());
            if (extder && !extder->HasFilamentInExt() ||
                (extder->GetSlotNow().ams_id != ams_id || extder->GetSlotNow().slot_id != slot_id)) {
                unload_error_info = _L("The selected slot is not loaded in the extruder.");
            };
        } else {
            if (obj->GetFilaSwitch()->IsInstalled()) {
                unload_error_info = _L("The selected slot is not loaded in the extruder.");
            } else {
                unload_error_info = _L("No extruder found for the selected slot.");
            }
        }
    }
};

void StatusPanel::update_ams_control_state(std::string ams_id, std::string slot_id)
{
    wxString load_error_info, unload_error_info;
    sGetSwitchInfo(obj, ams_id, slot_id, load_error_info, unload_error_info);
    m_ams_control->EnableLoadFilamentBtn(load_error_info.empty(), ams_id, slot_id, load_error_info);
    m_ams_control->EnableUnLoadFilamentBtn(unload_error_info.empty(), ams_id, slot_id, unload_error_info);

    //cj_3
    bool enable_eject = false;
    if (obj && !devPrinterUtil::IsVirtualSlot(ams_id)) {
        auto ams_iter = obj->GetFilaSystem()->GetAmsList().find(ams_id);
        if (ams_iter != obj->GetFilaSystem()->GetAmsList().end()) {
            auto tray_iter = ams_iter->second->GetTrays().find(slot_id);
            if (tray_iter != ams_iter->second->GetTrays().end() && tray_iter->second && tray_iter->second->is_exists) {
                enable_eject = true;
            }
        }
    }
    m_ams_control->EnableEjectFilamentBtn(enable_eject, ams_id, slot_id, wxEmptyString);
}


void StatusPanel::update_cali(MachineObject *obj)
{
    if (!obj) return;

    // disable calibration button in 2D
    if (!obj->GetInfo()->IsFdmMode()) {
        m_calibration_btn->SetToolTip(_L("Printer 2D mode does not support 3D calibration"));
        m_calibration_btn->SetLabel(_L("Calibration"));
        m_calibration_btn->Disable();
        return;
    } else if (!m_calibration_btn->IsEnabled()) {
        m_calibration_btn->SetToolTip(wxEmptyString);
        m_calibration_btn->Enable();
    }

    if (obj->is_calibration_running()) {
        m_calibration_btn->SetLabel(_L("Calibrating"));
        if (calibration_dlg && calibration_dlg->IsShown()) {
            m_calibration_btn->Disable();
        } else {
            m_calibration_btn->Enable();
        }
    } else {
        // IDLE
        m_calibration_btn->SetLabel(_L("Calibration"));
        // disable in printing
        if (obj->is_in_printing()) {
            m_calibration_btn->Disable();
        } else {
            m_calibration_btn->Enable();
        }
    }
}

void StatusPanel::update_calib_bitmap()
{
    m_current_print_mode = PrintingTaskType::NOT_CLEAR; // printing task might be changed when updating.
    if (calib_bitmap != nullptr) {
        delete calib_bitmap;
        calib_bitmap = nullptr;
    }
}

void StatusPanel::update_market_scoring(bool show)
{
    if (m_project_task_panel->is_market_scoring_show() != show)
    {
        m_project_task_panel->market_scoring_show(show);
        Layout();
    }
}

void StatusPanel::update_basic_print_data(bool def)
{
    if (def) {
        if (!obj) return;
        if (!obj->slice_info) return;
        wxString prediction = wxString::Format("%s", get_qdt_time_dhms(obj->slice_info->prediction));
        wxString weight = wxString::Format("%.2fg", obj->slice_info->weight);

        m_project_task_panel->show_priting_use_info(true, prediction, weight);
    } else {
        m_project_task_panel->show_priting_use_info(false, "0m", "0g");
    }
}

void StatusPanel::update_model_info()
{
    auto get_subtask_fn = [this](QDTModelTask* subtask) {
        CallAfter([this, subtask]() {
            if (obj && obj->subtask_id_ == subtask->task_id) { obj->set_modeltask(subtask); }
        });
    };

    if (wxGetApp().getAgent() && obj) {
        QDTSubTask* curr_task = obj->get_subtask();
        if (curr_task) {
            QDTModelTask* curr_model_task = obj->get_modeltask();
            if (!curr_model_task && !request_model_info_flag) {
                curr_model_task = new QDTModelTask();
                curr_model_task->task_id = curr_task->task_id;
                request_model_info_flag  = true;
                if (!curr_model_task->task_id.empty() && curr_model_task->task_id.compare("0") != 0) { wxGetApp().getAgent()->get_subtask(curr_model_task, get_subtask_fn); }
            }
        }
    }
}

void StatusPanel::update_subtask(MachineObject *obj)
{
    if (!obj) return;
    if (m_current_print_mode != PRINGINT) {
        if (calib_bitmap == nullptr) {
            m_calib_mode = get_obj_calibration_mode(obj, m_calib_method, cali_stage);
            if (m_calib_mode == CalibMode::Calib_None) m_current_print_mode = PRINGINT;
            // the printing task is calibrattion, not normal printing.
            else if (m_calib_mode != CalibMode::Calib_None) {
                m_current_print_mode = CALIBRATION;
                auto get_bitmap      = [](wxString &png_path, int width, int height) {
                    wxImage image(width, height);
                    image.LoadFile(png_path, wxBITMAP_TYPE_PNG);
                    image = image.Scale(width, height, wxIMAGE_QUALITY_NORMAL);
                    return wxBitmap(image);
                };
                wxString png_path = "";
                int      width    = m_project_task_panel->get_bitmap_thumbnail()->GetSize().x;
                int      height   = m_project_task_panel->get_bitmap_thumbnail()->GetSize().y;
                if (m_calib_method == CALI_METHOD_AUTO || m_calib_method == CalibrationMethod::CALI_METHOD_NEW_AUTO) {
                    std::string image_name = obj->get_auto_pa_cali_thumbnail_img_str();
                    if (m_calib_mode == CalibMode::Calib_PA_Line) {
                        if (obj->is_multi_extruders()) {
                            int cur_ext_id = obj->GetExtderSystem()->GetCurrentExtderId();
                            if (cur_ext_id == 0) {
                                image_name += "_right";
                            } else {
                                image_name += "_left";
                            }
                        }
                        png_path = (boost::format("%1%/images/%2%.png") % resources_dir() % image_name).str();
                    } else if (m_calib_mode == CalibMode::Calib_Flow_Rate) {
                        png_path = (boost::format("%1%/images/flow_rate_calibration_auto.png") % resources_dir()).str();
                    }

                } else if (m_calib_method == CALI_METHOD_MANUAL) {
                    if (m_calib_mode == CalibMode::Calib_PA_Line) {
                        if (cali_stage == 0) { // Line mode
                            png_path = (boost::format("%1%/images/fd_calibration_manual.png") % resources_dir()).str();
                        } else if (cali_stage == 1) { // Pattern mode
                            png_path = (boost::format("%1%/images/fd_pattern_manual_device.png") % resources_dir()).str();
                        }
                    }
                }
                if (png_path != "") {
                    calib_bitmap  = new wxBitmap;
                    *calib_bitmap = get_bitmap(png_path, width, height);
                }
            }
        }
        if (calib_bitmap != nullptr) m_project_task_panel->set_thumbnail_img(*calib_bitmap, "");
    }

    m_project_task_panel->show_layers_num(obj->is_support_layer_num);

    update_model_info();
    update_partskip_button(obj);
    update_printer_parts_options(obj);

    if (obj->is_system_printing() || obj->is_in_calibration()) {
        reset_printing_values();
    } else if (obj->is_in_printing() || obj->print_status == "FINISH") {
        m_project_task_panel->update_subtask_name(wxString::Format("%s", GUI::from_u8(obj->subtask_name)));

        if (obj->get_modeltask() && obj->get_modeltask()->design_id > 0) {
            m_project_task_panel->show_profile_info(wxString::FromUTF8(obj->get_modeltask()->profile_name));
        } else {
            m_project_task_panel->show_profile_info(false);
        }

        // update thumbnail
        if (obj->is_sdcard_printing()) {
            update_basic_print_data(false);
            update_sdcard_subtask(obj);
        } else {
            update_basic_print_data(true);
            update_cloud_subtask(obj);
        }

        update_partskip_subtask(obj);

        if (obj->is_in_prepare() || obj->print_status == "SLICING") {
            m_project_task_panel->market_scoring_show(false);
            m_project_task_panel->get_request_failed_panel()->Hide();
            m_project_task_panel->enable_partskip_button(nullptr, false);
            m_project_task_panel->enable_abort_button(false);
            m_project_task_panel->enable_pause_resume_button(false, "pause_disable");
            wxString prepare_text;
            bool     show_percent = true;

            if (obj->is_in_prepare()) {
                prepare_text = wxString::Format(_L("Downloading..."));
            } else if (obj->print_status == "SLICING") {
                if (obj->queue_number <= 0) {
                    prepare_text = wxString::Format(_L("Cloud Slicing..."));
                } else {
                    prepare_text = wxString::Format(_L("In Cloud Slicing Queue, there are %s tasks ahead."), std::to_string(obj->queue_number));
                    show_percent = false;
                }
            } else
                prepare_text = wxString::Format(_L("Downloading..."));

            if (obj->gcode_file_prepare_percent >= 0 && obj->gcode_file_prepare_percent <= 100 && show_percent)
                prepare_text += wxString::Format("(%d%%)", obj->gcode_file_prepare_percent);

            m_project_task_panel->update_stage_value_with_machine(obj->get_curr_stage().IsEmpty()? prepare_text : obj->get_curr_stage(), 0, obj);
            m_project_task_panel->update_progress_percent(NA_STR, wxEmptyString);
            m_project_task_panel->update_left_time(NA_STR);
            m_project_task_panel->update_layers_num(true, wxString::Format(_L("Layer: %s"), NA_STR));
            m_project_task_panel->update_subtask_name(wxString::Format("%s", GUI::from_u8(obj->subtask_name)));

            if (obj->get_modeltask() && obj->get_modeltask()->design_id > 0) {
                m_project_task_panel->show_profile_info(true, wxString::FromUTF8(obj->get_modeltask()->profile_name));
            } else {
                m_project_task_panel->show_profile_info(false);
            }
            update_basic_print_data(false);
        } else {
            if (obj->can_resume()) {
                m_project_task_panel->enable_pause_resume_button(true, "resume");
            } else {
                m_project_task_panel->enable_pause_resume_button(true, "pause");
            }
            m_project_task_panel->enable_partskip_button(obj, true);
            // update printing stage
            m_project_task_panel->update_left_time(obj->mc_left_time);
            if (obj->subtask_) {
                m_project_task_panel->update_stage_value_with_machine(obj->get_curr_stage(), obj->subtask_->task_progress, obj);
                m_project_task_panel->update_progress_percent(wxString::Format("%d", obj->subtask_->task_progress), "%");
                m_project_task_panel->update_layers_num(true, wxString::Format(_L("Layer: %d/%d"), obj->curr_layer, obj->total_layers));

            } else {
                m_project_task_panel->update_stage_value_with_machine(obj->get_curr_stage(), 0, obj);
                m_project_task_panel->update_progress_percent(NA_STR, wxEmptyString);
                m_project_task_panel->update_layers_num(true, wxString::Format(_L("Layer: %s"), NA_STR));
            }

            if (obj->is_printing_finished()) {
                //cj_4
                // Reset the whole printing progress UI exactly once when the job
                // transitions from "printing" to "finished".
                if (!m_printing_finished_handled) {
                    reset_printing_values();
                    m_printing_finished_handled = true;
                }
                obj->update_model_task();
                m_project_task_panel->enable_abort_button(false);
                m_project_task_panel->enable_partskip_button(nullptr, false);
                m_project_task_panel->enable_pause_resume_button(false, "resume_disable");
                // is makeworld subtask
                if (wxGetApp().has_model_mall() && obj->is_makeworld_subtask()) {
                    // has model mall rating result
                    if (obj && obj->rating_info && obj->rating_info->request_successful) {
                        m_project_task_panel->get_request_failed_panel()->Hide();
                        BOOST_LOG_TRIVIAL(info) << "model mall result request successful";
                        // has start count
                        if (!m_project_task_panel->get_star_count_dirty()) {
                            if (obj->rating_info->start_count > 0) {
                                m_project_task_panel->set_star_count(obj->rating_info->start_count);
                                m_project_task_panel->set_star_count_dirty(true);
                                BOOST_LOG_TRIVIAL(info) << "Initialize scores";
                                m_project_task_panel->get_market_scoring_button()->Enable(true);
                                m_project_task_panel->set_has_reted_text(true);
                            } else {
                                m_project_task_panel->set_star_count(0);
                                m_project_task_panel->set_star_count_dirty(false);
                                m_project_task_panel->get_market_scoring_button()->Enable(false);
                                m_project_task_panel->set_has_reted_text(false);
                            }
                        }
                        update_market_scoring(true);
                    } else if (obj && obj->rating_info && !obj->rating_info->request_successful) {
                        BOOST_LOG_TRIVIAL(info) << "model mall result request failed";
                        if (403 != obj->rating_info->http_code) {
                            BOOST_LOG_TRIVIAL(info) << "Request need retry";
                            m_project_task_panel->get_market_retry_buttom()->Enable(!obj->get_model_mall_result_need_retry);
                            m_project_task_panel->get_request_failed_panel()->Show();
                        } else {
                            BOOST_LOG_TRIVIAL(info) << "Request rejected";
                        }
                    }
                } else {
                    update_market_scoring(false);
                }
            } else { // model printing is not finished, hide scoring page
                m_project_task_panel->enable_abort_button(true);
                m_project_task_panel->market_scoring_show(false);
                m_project_task_panel->get_request_failed_panel()->Hide();
            }
        }
    } else {
        reset_printing_values();
    }

    m_project_task_panel->update_pausing_state(obj->GetStatus()->GetJobState() == DevJobState::JobStatePausing);
    m_project_task_panel->update_stopping_state(obj->GetStatus()->GetJobState() == DevJobState::JobStateStoppping);
}

void StatusPanel::update_partskip_subtask(MachineObject *obj)
{
    //cj_4
    // Display-only phase. MachineObject::m_partskip_ids is no longer consulted
    // because skipped state is read straight out of slice_info.config every
    // time the dialog is opened. The button label only reflects the last
    // "apply" performed from this session (held by the project task panel).
    if (!obj) return;
    if (!obj->subtask_) return;

    auto partskip_button = m_project_task_panel->get_partskip_button();
    if (partskip_button) {
        int part_cnt = 0;
        if (m_project_task_panel->get_part_skipped_dirty() > 0) {
            m_project_task_panel->set_part_skipped_dirty(m_project_task_panel->get_part_skipped_dirty() - 1);
            part_cnt = m_project_task_panel->get_part_skipped_count();
        }
        if (part_cnt > 0)
            partskip_button->SetLabel(wxString::Format(_L("(%d)"), part_cnt));
        else
            partskip_button->SetLabel("");
    }
    //cj_4
    // PartSkipDialog::UpdatePartsStateFromPrinter was removed: the dialog now
    // sources skipped state from slice_info.config on open/retry and does not
    // expose a push-style update API.
}

void StatusPanel::update_cloud_subtask(MachineObject *obj)
{
    if (!obj) return;
    if (!obj->subtask_) return;

    if (is_task_changed(obj)) {
        obj->set_modeltask(nullptr);
        obj->free_slice_info();
        reset_printing_values();
        BOOST_LOG_TRIVIAL(info) << "monitor: change to sub task id = " << obj->subtask_->task_id;
        if (web_request.IsOk() && web_request.GetState() == wxWebRequest::State_Active) {
            BOOST_LOG_TRIVIAL(info) << "web_request: cancelled";
            web_request.Cancel();
        }
        m_start_loading_thumbnail = true;
    }

    if (m_start_loading_thumbnail) {
        update_calib_bitmap();
        if (obj->slice_info) {
            m_request_url = wxString(obj->slice_info->thumbnail_url);
            if (!m_request_url.IsEmpty()) {
                wxImage                               img;
                std::map<wxString, wxImage>::iterator it = img_list.find(m_request_url);
                if (it != img_list.end()) {
                    if (m_current_print_mode != PrintingTaskType::CALIBRATION ||
                        (m_calib_mode == CalibMode::Calib_Flow_Rate && m_calib_method == CalibrationMethod::CALI_METHOD_MANUAL)) {
                        img                = it->second;
                        wxImage resize_img = img.Scale(m_project_task_panel->get_bitmap_thumbnail()->GetSize().x, m_project_task_panel->get_bitmap_thumbnail()->GetSize().y);
                        m_project_task_panel->set_thumbnail_img(resize_img, "");
                        m_project_task_panel->set_brightness_value(get_brightness_value(resize_img));
                    }
                    if (this->obj) {
                        m_project_task_panel->set_plate_index(obj->m_plate_index);
                    } else {
                        m_project_task_panel->set_plate_index(-1);
                    }
                    task_thumbnail_state = ThumbnailState::TASK_THUMBNAIL;
                    // BOOST_LOG_TRIVIAL(trace) << "web_request: use cache image";
                } else {
                    web_request = wxWebSession::GetDefault().CreateRequest(this, m_request_url);

#if !QDT_RELEASE_TO_PUBLIC
                    // BOOST_LOG_TRIVIAL(trace) << "monitor: start request thumbnail, url = " << m_request_url;
#endif
                    web_request.Start();
                    m_start_loading_thumbnail = false;
                }
            }
        }
    }
}

void StatusPanel::update_sdcard_subtask(MachineObject *obj)
{
    if (!obj) return;

    if (!m_load_sdcard_thumbnail) {
        update_calib_bitmap();
        if (m_current_print_mode != PrintingTaskType::CALIBRATION) {
            m_project_task_panel->set_thumbnail_img(m_thumbnail_sdcard.bmp(), m_thumbnail_sdcard.name());
        }
        task_thumbnail_state    = ThumbnailState::SDCARD_THUMBNAIL;
        m_load_sdcard_thumbnail = true;
    }
}

void StatusPanel::reset_printing_values()
{
    m_project_task_panel->update_pausing_state(false);
    m_project_task_panel->update_stopping_state(false);
    m_project_task_panel->enable_partskip_button(nullptr, false);
    m_project_task_panel->enable_pause_resume_button(false, "pause_disable");
    m_project_task_panel->enable_abort_button(false);
    m_project_task_panel->reset_printing_value();
    m_project_task_panel->update_subtask_name(NA_STR);
    m_project_task_panel->show_profile_info(false);
    // m_project_task_panel->update_stage_value_with_machine(wxEmptyString, 0, obj);
    m_project_task_panel->update_stage_value_with_machine(wxEmptyString, 0, obj);
    // obj->get_curr_stage()
    m_project_task_panel->update_progress_percent(NA_STR, wxEmptyString);

    m_project_task_panel->market_scoring_show(false);
    m_project_task_panel->get_request_failed_panel()->Hide();
    update_basic_print_data(false);
    m_project_task_panel->update_left_time(NA_STR);
    m_project_task_panel->update_finish_time(NA_STR);
    m_project_task_panel->update_layers_num(true, wxString::Format(_L("Layer: %s"), NA_STR));
    update_calib_bitmap();
    m_current_print_mode = PrintingTaskType::PRINGINT;

    task_thumbnail_state      = ThumbnailState::PLACE_HOLDER;
    m_start_loading_thumbnail = false;
    m_load_sdcard_thumbnail   = false;
    skip_print_error          = 0;

    //cj_4
    // Re-arm the one-shot finish transition so the next time we switch
    // from "printing" to "finished" the UI is initialized again.
    m_printing_finished_handled = false;
}

void StatusPanel::on_axis_ctrl_xy(wxCommandEvent &event)
{

    //dk12
    if(event.GetInt() < 0 || event.GetInt() > 8){
        return;
    }
    if (event.GetInt() == 8) { 
        postEventValueAndEnable(EVTSET_RETURN_SAFEHOME, 1, "value"); 
        return;
    }
    if (m_homed_axes == "") {
        show_recenter_dialog();
        return;
    }
    // cj_1 
    // Each button has a corresponding number. The ones in the x-axis direction are 1, 3, 5, 7,
    //  and those in the y-axis direction are 0, 2, 4, 6. The one in the middle is 8.
    //check is at home

	if (event.GetInt() == 0) { postEventValueAndEnable(EVTSET_Y_AXIS, 10,"value"); }
	else if (event.GetInt() == 1) { postEventValueAndEnable(EVTSET_X_AXIS, -10, "value"); }
	else if (event.GetInt() == 2) { postEventValueAndEnable(EVTSET_Y_AXIS, -10, "value"); }
	else if (event.GetInt() == 3) { postEventValueAndEnable(EVTSET_X_AXIS, 10, "value"); }
	else if (event.GetInt() == 4) { postEventValueAndEnable(EVTSET_Y_AXIS, 1, "value"); }
	else if (event.GetInt() == 5) { postEventValueAndEnable(EVTSET_X_AXIS, -1, "value"); }
	else if (event.GetInt() == 6) { postEventValueAndEnable(EVTSET_Y_AXIS, -1, "value"); }
	else if (event.GetInt() == 7) { postEventValueAndEnable(EVTSET_X_AXIS, 1, "value"); }
    

    if (!obj) return;

    // check is at home
    static std::unordered_set<int> s_x_ctrl_idxes{1, 3, 5, 7};
    static std::unordered_set<int> s_y_ctrl_idxes{0, 2, 4, 6};
    if (s_x_ctrl_idxes.count(event.GetInt()) != 0 && !obj->GetAxis()->IsAxisAtHomeX()) {
        BOOST_LOG_TRIVIAL(info) << "axis x is not at home";
        show_recenter_dialog();
        return;
    } else if (s_y_ctrl_idxes.count(event.GetInt()) != 0 && !obj->GetAxis()->IsAxisAtHomeY()) {
        BOOST_LOG_TRIVIAL(info) << "axis y is not at home";
        show_recenter_dialog();
        return;
    }

    if (event.GetInt() == 0) {
        obj->GetAxis()->Ctrl_Axis("Y", 1.0, 10.0f, 3000);
    } else if (event.GetInt() == 1) {
        obj->GetAxis()->Ctrl_Axis("X", 1.0, -10.0f, 3000);
    } else if (event.GetInt() == 2) {
        obj->GetAxis()->Ctrl_Axis("Y", 1.0, -10.0f, 3000);
    } else if (event.GetInt() == 3) {
        obj->GetAxis()->Ctrl_Axis("X", 1.0, 10.0f, 3000);
    } else if (event.GetInt() == 4) {
        obj->GetAxis()->Ctrl_Axis("Y", 1.0, 1.0f, 3000);
    } else if (event.GetInt() == 5) {
        obj->GetAxis()->Ctrl_Axis("X", 1.0, -1.0f, 3000);
    } else if (event.GetInt() == 6) {
        obj->GetAxis()->Ctrl_Axis("Y", 1.0, -1.0f, 3000);
    } else if (event.GetInt() == 7) {
        obj->GetAxis()->Ctrl_Axis("X", 1.0, 1.0f, 3000);
    } else if (event.GetInt() == 8) {
        if (axis_go_home_dlg == nullptr) {
            axis_go_home_dlg = new SecondaryCheckDialog(this->GetParent(), wxID_ANY, _L("Auto homing"));
            axis_go_home_dlg->update_text(_L("Are you sure you want to trigger auto homing?"));
            axis_go_home_dlg->m_button_ok->SetLabel(_L("Homing"));
            axis_go_home_dlg->Bind(EVT_SECONDARY_CHECK_CONFIRM, [this](wxCommandEvent &e) {
                if (obj) {
                    obj->GetAxis()->Ctrl_GoHome();
                }
            });
        }
        axis_go_home_dlg->on_show();
    }
}

bool StatusPanel::check_axis_z_at_home(MachineObject *obj)
{
    if (obj) {
        if (!obj->GetAxis()->IsAxisAtHomeZ()) {
            BOOST_LOG_TRIVIAL(info) << "axis z is not at home";
            show_recenter_dialog();
            return false;
        }
        return true;
    }
    return false;
}

void StatusPanel::on_axis_ctrl_z_up_10(wxCommandEvent &event)
{
//cj_1
	if (m_homed_axes == "") {
		show_recenter_dialog();
		return;
	}
    postEventValueAndEnable(EVTSET_Z_AXIS, -10, "value");
    if (obj) {
        obj->GetAxis()->Ctrl_Axis("Z", 1.0, -10.0f, 900);
        if (!check_axis_z_at_home(obj)) return;
    }
}

void StatusPanel::on_axis_ctrl_z_up_1(wxCommandEvent &event)
{
//cj_1
	if (m_homed_axes == "") {
		show_recenter_dialog();
		return;
	}
    postEventValueAndEnable(EVTSET_Z_AXIS, -1, "value");
    if (obj) {
        obj->GetAxis()->Ctrl_Axis("Z", 1.0, -1.0f, 900);
        if (!check_axis_z_at_home(obj)) return;
    }
}

void StatusPanel::on_axis_ctrl_z_down_1(wxCommandEvent &event)
{
//cj_1
	if (m_homed_axes == "") {
		show_recenter_dialog();
		return;
	}
    postEventValueAndEnable(EVTSET_Z_AXIS, 1, "value");
    if (obj) {
        obj->GetAxis()->Ctrl_Axis("Z", 1.0, 1.0f, 900);
        if (!check_axis_z_at_home(obj)) return;
    }
}

void StatusPanel::on_axis_ctrl_z_down_10(wxCommandEvent &event)
{
//cj_1
	if (m_homed_axes == "") {
		show_recenter_dialog();
		return;
	}
    postEventValueAndEnable(EVTSET_Z_AXIS, 10, "value");
    if (obj) {
        obj->GetAxis()->Ctrl_Axis("Z", 1.0, 10.0f, 900);
        if (!check_axis_z_at_home(obj)) return;
    }
}

void StatusPanel::axis_ctrl_e_hint(bool up_down)
{
    if (ctrl_e_hint_dlg == nullptr) {
        /* ctrl_e_hint_dlg = new SecondaryCheckDialog(this->GetParent(), wxID_ANY, _L("Warning"), SecondaryCheckDialog::ButtonStyle::CONFIRM_AND_CANCEL, wxDefaultPosition,
         wxDefaultSize, wxCLOSE_BOX, true); ctrl_e_hint_dlg->update_text(_L("Please heat the nozzle to above 170 degree before loading or unloading filament."));
         ctrl_e_hint_dlg->m_show_again_checkbox->Hide();
         ctrl_e_hint_dlg->m_button_cancel->Hide();
         ctrl_e_hint_dlg->m_staticText_release_note->SetMaxSize(wxSize(FromDIP(360), -1));
         ctrl_e_hint_dlg->m_staticText_release_note->SetMinSize(wxSize(FromDIP(360), -1));
         ctrl_e_hint_dlg->Fit();*/
        ctrl_e_hint_dlg = new MessageDialog(this, _L("Please heat the nozzle to above 170 degree before loading or unloading filament."), wxString(_L("Warning")),
                                            wxOK | wxCENTER);
    }
    ctrl_e_hint_dlg->ShowModal();
    // ctrl_e_hint_dlg->on_show();
}

void StatusPanel::on_axis_ctrl_e_up_10(wxCommandEvent& event)
{
    //cj_1
    if (!judgeAxis())
    {
        return;
    }
    postEventValueAndEnable(EVTSET_BACK, 10, "value");
    if (obj) {
        auto ext = obj->GetExtderSystem()->GetCurrentExtder();
        if (ext && ext->GetCurrentTemp() >= TEMP_THRESHOLD_ALLOW_E_CTRL) {
            if (obj->is_enable_np) {
                obj->command_extruder_control(ext->GetExtId(), -10.0f);
            } else {
                obj->GetAxis()->Ctrl_Axis("E", 1.0, -10.0f, 900);
            }
        } else {
            axis_ctrl_e_hint(true);
        }
    }
}

void StatusPanel::on_axis_ctrl_e_down_10(wxCommandEvent& event)
{
    //cj_1
	if (!judgeAxis())
	{
		return;
	}
	postEventValueAndEnable(EVTSET_EXTRUESION, 10, "value");

    if (obj) {
        auto ext = obj->GetExtderSystem()->GetCurrentExtder();
        if (ext && ext->GetCurrentTemp() >= TEMP_THRESHOLD_ALLOW_E_CTRL)
        {
            if (obj->is_enable_np) {
                obj->command_extruder_control(ext->GetExtId(), 10.0f);
            } else {
                obj->GetAxis()->Ctrl_Axis("E", 1.0, 10.0f, 900);
            }
        } else {
            axis_ctrl_e_hint(false);
        }
    }
}

void StatusPanel::on_set_bed_temp()
{
//cj_1
    // Maker control signal EVTSET_HEATERBED_TEMPERATURE
    wxString str = m_tempCtrl_bed->GetTextCtrl()->GetValue();
    long temp = 0;
    str.ToLong(&temp);
	wxCommandEvent event(EVTSET_HEATERBED_TEMPERATURE);
	event.SetInt(temp);
	event.SetString("value");
	wxPostEvent(this, event);
        

    if (!obj) {return;}

    try {
        long bed_temp;
        if (str.ToLong(&bed_temp) && obj) {
            set_hold_count(m_temp_bed_timeout);

            int limit = obj->get_bed_temperature_limit();
            if (obj->bed_temp_range.size() > 1) { limit = obj->bed_temp_range[1]; }

            if (bed_temp >= limit) {
                BOOST_LOG_TRIVIAL(info) << "can not set over limit = " << limit << ", set temp = " << bed_temp;
                bed_temp = limit;
                m_tempCtrl_bed->SetTagTemp(wxString::Format("%d", bed_temp));
                m_tempCtrl_bed->Warning(false);
            }
            obj->command_set_bed(bed_temp);
        }
    } catch (...) {
        ;
    }
}

void StatusPanel::on_set_nozzle_temp(int nozzle_id)
{
//cj_1
	wxString str = m_tempCtrl_nozzle->GetTextCtrl()->GetValue();
	long temp = 0;
	str.ToLong(&temp);
	wxCommandEvent event(EVTSET_EXTRUDER_TEMPERATURE);
	event.SetInt(temp);
	event.SetString("value");
	wxPostEvent(this, event);

    if (!obj) {return;}

    try {
        long nozzle_temp;

        const auto& extder = obj->GetExtderSystem()->GetExtderById(nozzle_id);
        if (!extder) {
            return;
        }

        if (!extder->HasNozzleInstalled()) {
            // en: The extruder hotend not detected. Cannot set nozzle temperature.
            MessageDialog msg_dlg(this, _L("Right extruder hotend not detected. Cannot set nozzle temperature."), _L("Warning"), wxICON_WARNING | wxOK);
            msg_dlg.ShowModal();
            return;
        }

        if (nozzle_id == MAIN_EXTRUDER_ID) {
            wxString str = m_tempCtrl_nozzle->GetTextCtrl()->GetValue();
            if (str.ToLong(&nozzle_temp) && obj) {
                set_hold_count(m_temp_nozzle_timeout);
                if (nozzle_temp > m_tempCtrl_nozzle->get_max_temp()) {
                    nozzle_temp = m_tempCtrl_nozzle->get_max_temp();
                    m_tempCtrl_nozzle->SetTagTemp(wxString::Format("%d", nozzle_temp));
                    m_tempCtrl_nozzle->Warning(false);
                }
                if (m_tempCtrl_nozzle->GetCurrType() == TempInputType::TEMP_OF_NORMAL_TYPE) {
                    obj->command_set_nozzle(nozzle_temp);
                } else {
                    obj->command_set_nozzle_new(MAIN_EXTRUDER_ID, nozzle_temp);
                }
            }
        }

        if (nozzle_id == DEPUTY_EXTRUDER_ID) {
            wxString str = m_tempCtrl_nozzle_deputy->GetTextCtrl()->GetValue();
            if (str.ToLong(&nozzle_temp) && obj) {
                set_hold_count(m_temp_nozzle_deputy_timeout);
                if (nozzle_temp > m_tempCtrl_nozzle_deputy->get_max_temp()) {
                    nozzle_temp = m_tempCtrl_nozzle_deputy->get_max_temp();
                    m_tempCtrl_nozzle_deputy->SetTagTemp(wxString::Format("%d", nozzle_temp));
                    m_tempCtrl_nozzle_deputy->Warning(false);
                }
                obj->command_set_nozzle_new(DEPUTY_EXTRUDER_ID, nozzle_temp);
            }
        }
    } catch (...) {
        ;
    }
}

void StatusPanel::on_set_chamber_temp()
{
//cj_1
	wxString str1 = m_tempCtrl_chamber->GetTextCtrl()->GetValue();
	long temp = 0;
	str1.ToLong(&temp);
	wxCommandEvent event(EVTSET_CHAMBER_TEMPERATURE);
	event.SetInt(temp);
	event.SetString("value");
	wxPostEvent(this, event);


    if (!obj) {return;}

    wxString str = m_tempCtrl_chamber->GetTextCtrl()->GetValue();
    try {
        long chamber_temp;
        if (str.ToLong(&chamber_temp) && obj) {
            set_hold_count(m_temp_chamber_timeout);
            if (chamber_temp > m_tempCtrl_chamber->get_max_temp()) {
                chamber_temp = m_tempCtrl_chamber->get_max_temp();
                m_tempCtrl_chamber->SetTagTemp(wxString::Format("%d", chamber_temp));
                m_tempCtrl_chamber->Warning(false);
            }

            if (obj->is_in_printing() && obj->GetFan()->GetSupportAirduct() && obj->GetFan()->is_at_cooling_mode()) {
#ifndef __APPLE__
                MessageDialog champer_switch_head_dlg(this, _L("Chamber temperature cannot be changed in cooling mode while printing."), wxEmptyString, wxICON_WARNING | wxOK);
#else
                wxMessageDialog champer_switch_head_dlg(this, _L("Chamber temperature cannot be changed in cooling mode while printing."), wxEmptyString, wxICON_WARNING | wxOK);
#endif
                champer_switch_head_dlg.ShowModal();
                return;
            } else if (!obj->GetFan()->is_at_heating_mode() && chamber_temp >= obj->GetConfig()->GetChamberTempSwitchHeat()) {
#ifndef __APPLE__
                MessageDialog champer_switch_head_dlg(this,
                                                      _L("If the chamber temperature exceeds 40\u2103, the system will automatically switch to heating mode. "
                                                         "Please confirm whether to switch."),
                                                      wxEmptyString, wxICON_WARNING | wxOK | wxCANCEL);
#else
                /*STUDIO-10386 MessageDialog here may cause block in macOS, use wxMessageDialog*/
                wxMessageDialog champer_switch_head_dlg(this,
                                                        _L("If the chamber temperature exceeds 40\u2103, the system will automatically switch to heating mode. "
                                                           "Please confirm whether to switch."),
                                                        wxEmptyString, wxICON_WARNING | wxOK | wxCANCEL);
#endif
                if (champer_switch_head_dlg.ShowModal() != wxID_OK) { return; }
            }

            obj->GetChamber()->CtrlSetChamberTemp(chamber_temp);
        }
    } catch (...) {
        ;
    }
}

void StatusPanel::on_ams_load(SimpleEvent &event)
{
    //cj_1
    wxCommandEvent e;
    e.SetEventType(EVTSET_FILAMENT_LOAD);
    e.SetInt(curSelectSlotIndex);
    wxPostEvent(this, e);

    BOOST_LOG_TRIVIAL(info) << "on_ams_load";
    on_ams_load_curr();
}

void StatusPanel::update_load_with_temp()
{
    if (!obj->is_filament_at_extruder()) {
        m_is_load_with_temp = true;
    } else {
        m_is_load_with_temp = false;
    }
}

wxString StatusPanel::getTrayName(const std::string amsID, const std::string slotID)
{
    if (!amsID.empty() && !slotID.empty())
    {
        std::shared_ptr<DevFilaSystem> filaSys = obj->GetFilaSystem();
        if (filaSys != nullptr)
        {
            DevAms* ams = filaSys->GetAmsById(amsID);
            if (ams != nullptr)
            {
               int tray_id = ams->GetTrayId(atoi(slotID.c_str()));
               return wxGetApp().transition_tridid(tray_id);
            }
        }
    }
    return wxString();
}

void StatusPanel::on_ams_load_curr()
{
    if (obj) {
        std::string curr_ams_id = m_ams_control->GetCurentAms();
        std::string curr_can_id = m_ams_control->GetCurrentCan(curr_ams_id);

        std::optional<int> extruder_id = std::nullopt;
        if (obj->GetFilaSwitch() && obj->GetFilaSwitch()->IsInstalled()) {
            if (!obj->GetFilaSwitch()->IsReady()) {
                MessageDialog msg_dlg(nullptr, _L("The Filament Track Switch has not been setup. Please setup on printer."), wxEmptyString, wxICON_WARNING | wxOK);
                msg_dlg.ShowModal();
                return;
            }

            std::vector<std::pair<std::string, std::string>> extruderSlots(2, {"", ""});
            if (auto ext = obj->GetExtderSystem()->GetExtderById(MAIN_EXTRUDER_ID); ext.has_value())
            {
                if (ext->HasFilamentInExt())
                {
                    extruderSlots[MAIN_EXTRUDER_ID] = {ext->GetSlotNow().ams_id, ext->GetSlotNow().slot_id};
                }
            }
            if (auto ext = obj->GetExtderSystem()->GetExtderById(DEPUTY_EXTRUDER_ID); ext.has_value())
            {
                if (ext->HasFilamentInExt())
                {
                    extruderSlots[DEPUTY_EXTRUDER_ID] = {ext->GetSlotNow().ams_id, ext->GetSlotNow().slot_id};
                }
            }

            FeedDirectionDialog dialog(nullptr, 2, obj->printer_type);
            dialog.SetExtruderMapping(obj, curr_ams_id, curr_can_id, extruderSlots);
            auto rtn = dialog.ShowModal();

            if (rtn != wxID_OK)
            {
                return;
            }
            extruder_id = dialog.GetExtruderID();
        }

        update_load_with_temp();
        // virtual tray
        if (curr_ams_id.compare(std::to_string(VIRTUAL_TRAY_MAIN_ID)) == 0 || curr_ams_id.compare(std::to_string(VIRTUAL_TRAY_DEPUTY_ID)) == 0) {
            int vt_slot_idx = 0;
            if (curr_ams_id.compare(std::to_string(VIRTUAL_TRAY_DEPUTY_ID)) == 0) { vt_slot_idx = 1; }

            int         old_temp  = -1;
            int         new_temp  = -1;
            DevAmsTray *curr_tray = &obj->vt_slot[vt_slot_idx];

            if (!curr_tray) return;

            try {
                if (!curr_tray->nozzle_temp_max.empty() && !curr_tray->nozzle_temp_min.empty())
                    old_temp = (atoi(curr_tray->nozzle_temp_min.c_str()) + atoi(curr_tray->nozzle_temp_max.c_str())) / 2;
                if (!curr_tray->nozzle_temp_max.empty() && !curr_tray->nozzle_temp_min.empty())
                    new_temp = (atoi(curr_tray->nozzle_temp_min.c_str()) + atoi(curr_tray->nozzle_temp_max.c_str())) / 2;
            } catch (...) {
                ;
            }

            if (obj->is_enable_np || obj->is_enable_ams_np) {
                try {
                    if (!curr_ams_id.empty() && !curr_can_id.empty()) { obj->command_ams_change_filament(true, curr_ams_id, "0", old_temp, new_temp, extruder_id); }
                } catch (...) {}
            } else {
                obj->command_ams_change_filament(true, "254", "0", old_temp, new_temp, extruder_id);
            }
        }

        std::map<std::string, DevAms *>::iterator it = obj->GetFilaSystem()->GetAmsList().find(curr_ams_id);
        if (it == obj->GetFilaSystem()->GetAmsList().end()) {
            // BOOST_LOG_TRIVIAL(trace) << "ams: find " << curr_ams_id << " failed";
            return;
        }
        auto tray_it = it->second->GetTrays().find(curr_can_id);
        if (tray_it == it->second->GetTrays().end()) {
            // BOOST_LOG_TRIVIAL(trace) << "ams: find " << curr_can_id << " failed";
            return;
        }
        DevAmsTray *curr_tray = obj->get_curr_tray();
        DevAmsTray *targ_tray = obj->get_ams_tray(curr_ams_id, curr_can_id);

        int old_temp = -1;
        int new_temp = -1;

        if (curr_tray && targ_tray) {
            try {
                if (!curr_tray->nozzle_temp_max.empty() && !curr_tray->nozzle_temp_min.empty())
                    old_temp = (atoi(curr_tray->nozzle_temp_min.c_str()) + atoi(curr_tray->nozzle_temp_max.c_str())) / 2;
                if (!targ_tray->nozzle_temp_max.empty() && !targ_tray->nozzle_temp_min.empty())
                    new_temp = (atoi(targ_tray->nozzle_temp_min.c_str()) + atoi(targ_tray->nozzle_temp_max.c_str())) / 2;
            } catch (...) {
                ;
            }
        }

        int tray_index = atoi(curr_ams_id.c_str()) * 4 + atoi(tray_it->second->id.c_str());

        if (obj->is_enable_np) {
            try {
                if (!curr_ams_id.empty() && !curr_can_id.empty()) { obj->command_ams_change_filament(true, curr_ams_id, curr_can_id, old_temp, new_temp, extruder_id); }
            } catch (...) {}
        } else {
            obj->command_ams_change_filament(true, curr_ams_id, curr_can_id, old_temp, new_temp, extruder_id);
        }
    }
}

void StatusPanel::on_ams_load_vams(wxCommandEvent &event)
{
    BOOST_LOG_TRIVIAL(info) << "on_ams_load_vams_tray";

    m_ams_control->SwitchAms(std::to_string(VIRTUAL_TRAY_MAIN_ID));
    on_ams_load_curr();
}

void StatusPanel::on_ams_switch(SimpleEvent &event)
{
    if (obj) {
        /*right*/
        if (auto ext = obj->GetExtderSystem()->GetExtderById(MAIN_EXTRUDER_ID); ext.has_value()) {
            if (ext->HasFilamentInExt()) {
                m_ams_control->SetAmsStep(ext->GetSlotNow().ams_id, ext->GetSlotNow().slot_id, MAIN_EXTRUDER_ID,
                                          AMSPassRoadType::AMS_ROAD_TYPE_LOAD, AMSPassRoadSTEP::AMS_ROAD_STEP_COMBO_LOAD_STEP2);
            } else {
                m_ams_control->SetAmsStep(ext->GetSlotNow().ams_id, ext->GetSlotNow().slot_id, MAIN_EXTRUDER_ID,
                                          AMSPassRoadType::AMS_ROAD_TYPE_UNLOAD, AMSPassRoadSTEP::AMS_ROAD_STEP_NONE);
            }

            m_ams_control->SetExtruder(ext->HasFilamentInExt(), MAIN_EXTRUDER_ID, ext->GetSlotNow().ams_id, ext->GetSlotNow().slot_id);
        }

        /*left*/
        if (auto ext = obj->GetExtderSystem()->GetExtderById(DEPUTY_EXTRUDER_ID); ext.has_value()) {
            if (ext->HasFilamentInExt()) {
                m_ams_control->SetAmsStep(ext->GetSlotNow().ams_id, ext->GetSlotNow().slot_id, DEPUTY_EXTRUDER_ID,
                                          AMSPassRoadType::AMS_ROAD_TYPE_LOAD, AMSPassRoadSTEP::AMS_ROAD_STEP_COMBO_LOAD_STEP2);
            } else {
                m_ams_control->SetAmsStep(ext->GetSlotNow().ams_id, ext->GetSlotNow().slot_id, DEPUTY_EXTRUDER_ID,
                                          AMSPassRoadType::AMS_ROAD_TYPE_UNLOAD, AMSPassRoadSTEP::AMS_ROAD_STEP_NONE);
            }

            m_ams_control->SetExtruder(ext->HasFilamentInExt(), DEPUTY_EXTRUDER_ID, ext->GetSlotNow().ams_id, ext->GetSlotNow().slot_id);
        }
    }
    //cj_3
    // SwitchAms clears m_down_road first; replay slot sync from device so lower feed path returns after changing AMS preview.
    if (m_ams_control && m_curSlotSync >= 0 && m_curSlotSync <= 16) {
        update_cur_slot(m_curSlotSync);
    }
}

void StatusPanel::on_ams_unload(SimpleEvent &event)
{

	//cj_1
	wxCommandEvent e;
	e.SetEventType(EVTSET_FILAMENT_UNLOAD);
	e.SetInt(curSelectSlotIndex);
	wxPostEvent(this, e);

    if (obj) {
        std::string curr_ams_id = m_ams_control->GetCurentAms();
        std::string curr_can_id = m_ams_control->GetCurrentCan(curr_ams_id);

        if (obj->is_enable_np) {
            try {
                for (auto ext : obj->GetExtderSystem()->GetExtruders()) {
                    if (ext.GetSlotNow().ams_id == curr_ams_id && ext.GetSlotNow().slot_id == curr_can_id) { obj->command_ams_change_filament(false, curr_ams_id, "255"); }
                }
            } catch (...) {}
        } else {
            obj->command_ams_change_filament(false, curr_ams_id, "255");
        }
    }
}

//cj_3
void StatusPanel::on_ams_eject(SimpleEvent &event)
{
    boost::ignore_unused(event);
    wxCommandEvent e;
    e.SetEventType(EVTSET_FILAMENT_EJECT);
    e.SetInt(curSelectSlotIndex);
    wxPostEvent(this, e);
}

void StatusPanel::on_ams_filament_backup(SimpleEvent &event)
{
//cj_1
    //if (obj) {
        AmsReplaceMaterialDialog* m_replace_material_popup = new AmsReplaceMaterialDialog(this);
       
        //cj_1
        std::map<
            std::tuple<int, std::string , std::string>,// type, type name, color hex code
            std::vector<std::string>  // group display name
        >colorGroups;
        int goupPre = 1;
        for (AMSinfo box : m_boxS) {
            char goupNo = 'A';
            for (Caninfo can : box.cans) {
                //GetAsString(wxC2S_HTML_SYNTAX)
                if (can.material_state != AMSCanType::AMS_CAN_TYPE_EMPTY) {

                    std::tuple<int, std::string, std::string > key{ can.ctype,
                        can.material_name.ToStdString(),
                        can.material_colour.GetAsString(wxC2S_HTML_SYNTAX).ToStdString() };
					colorGroups[key].push_back(  std::to_string(goupPre)+ std::string(1, goupNo));
                }
                ++goupNo;
            }
            ++goupPre;
        }

        std::vector<BackupGroupData>groupDatas;
		for (auto it = colorGroups.begin(); it != colorGroups.end(); ++it) {
            if (it->second.size() < 2) {
                continue;
            }
            BackupGroupData groupData;
            groupData.material = std::get<1>(it->first);
            for (std::string name : it->second) {
                groupData.group_info[name] = wxColour(std::get<2>(it->first));
            }
            groupDatas.push_back(groupData);
		}

        m_replace_material_popup->update_data(groupDatas);
        m_replace_material_popup->ShowModal();
    //}
}

void StatusPanel::on_ams_setting_click(SimpleEvent &event)
{
    //cj_1
    //if (obj) {
        if (!m_ams_setting_dlg) {
            m_ams_setting_dlg = new AMSSetting((wxWindow*)this, wxID_ANY);
        }

        //m_ams_setting_dlg->UpdateByObj(obj);
        m_ams_setting_dlg->update_insert_material_read_mode(m_auto_read_rfid,"");
        m_ams_setting_dlg->update_starting_read_mode(m_init_detect);
        m_ams_setting_dlg->update_switch_filament(m_auto_reload_detect);
        m_ams_setting_dlg->update_ams_img(nullptr);
        m_ams_setting_dlg->Show();
    //}
}

void StatusPanel::on_filament_extrusion_cali(wxCommandEvent &event)
{
    if (!m_extrusion_cali_dlg) m_extrusion_cali_dlg = new ExtrusionCalibration((wxWindow *) this, wxID_ANY);

    if (obj) {
        m_extrusion_cali_dlg->obj = obj;
        std::string ams_id        = m_ams_control->GetCurentAms();
        std::string tray_id       = m_ams_control->GetCurrentCan(ams_id);
        if (tray_id.empty() && ams_id.compare(std::to_string(VIRTUAL_TRAY_MAIN_ID)) != 0) {
            wxString txt = _L("Please select an BOX slot before calibration");
            MessageDialog msg_dlg(nullptr, txt, wxEmptyString, wxICON_WARNING | wxOK);
            msg_dlg.ShowModal();
            return;
        }

        int ams_id_int  = 0;
        int tray_id_int = 0;


        // set ams_filament id is is qdt filament
        if (devPrinterUtil::IsVirtualSlot(ams_id)) {
            // tray_id_int                           = VIRTUAL_TRAY_MAIN_ID;
            m_extrusion_cali_dlg->ams_filament_id = "";
        } else {
            ams_id_int  = atoi(ams_id.c_str());
            tray_id_int = atoi(tray_id.c_str());

            if (auto tray = obj->GetFilaSystem()->GetAmsTray(ams_id, tray_id)) {
                if (DevFilaSystem::IsQDT_Filament(tray->tag_uid))
                    m_extrusion_cali_dlg->ams_filament_id = tray->setting_id;
                else
                    m_extrusion_cali_dlg->ams_filament_id = "";
            }
        }

        try {
            m_extrusion_cali_dlg->m_ams_id  = ams_id_int;
            m_extrusion_cali_dlg->m_slot_id = tray_id_int;
            m_extrusion_cali_dlg->SetPosition(m_staticText_control->GetScreenPosition());
            m_extrusion_cali_dlg->Popup();
        } catch (...) {
            ;
        }
    }
}

void StatusPanel::on_filament_edit(wxCommandEvent &event)
{
    // update params
    if (!m_filament_setting_dlg) m_filament_setting_dlg = new AMSMaterialsSetting((wxWindow *) this, wxID_ANY);

    int  current_position_x = m_ams_control->GetScreenPosition().x;
    int  current_position_y = m_ams_control->GetScreenPosition().y - FromDIP(40);
    auto drect              = wxDisplay(GetParent()).GetGeometry().GetHeight() - FromDIP(50);
    current_position_y = current_position_y + m_filament_setting_dlg->GetSize().GetHeight() > drect ? drect - m_filament_setting_dlg->GetSize().GetHeight() : current_position_y;

    if (obj) {
        m_filament_setting_dlg->obj = obj;

        int ams_id  = event.GetInt();
        int slot_id = event.GetString().IsEmpty() ? 0 : std::stoi(event.GetString().ToStdString());

        try {
            m_filament_setting_dlg->ams_id  = ams_id;
            m_filament_setting_dlg->slot_id = slot_id;

            std::string sn_number;
            std::string filament;
            std::string temp_max;
            std::string temp_min;
            wxString    k_val;
            wxString    n_val;

            auto tray = obj->GetFilaSystem()->GetAmsTray(std::to_string(ams_id), std::to_string(slot_id));
            if (tray) {
                k_val         = wxString::Format("%.3f", tray->k);
                n_val         = wxString::Format("%.3f", tray->n);
                wxColor color = DevAmsTray::decode_color(tray->color);
                // m_filament_setting_dlg->set_color(color);

                std::vector<wxColour> cols;
                for (auto col : tray->cols) { cols.push_back(DevAmsTray::decode_color(col)); }
                m_filament_setting_dlg->set_ctype(tray->ctype);
                m_filament_setting_dlg->ams_filament_id = tray->setting_id;

                if (m_filament_setting_dlg->ams_filament_id.empty()) {
                    m_filament_setting_dlg->set_empty_color(color);
                } else {
                    m_filament_setting_dlg->set_color(color);
                    m_filament_setting_dlg->set_colors(cols);
                }

                m_filament_setting_dlg->m_is_third = !DevFilaSystem::IsQDT_Filament(tray->tag_uid);
                if (!m_filament_setting_dlg->m_is_third) {
                    sn_number = tray->uuid;
                    filament  = tray->sub_brands;
                    temp_max  = tray->nozzle_temp_max;
                    temp_min  = tray->nozzle_temp_min;
                }
            }

            m_filament_setting_dlg->Move(wxPoint(current_position_x, current_position_y));
            m_filament_setting_dlg->Popup(filament, sn_number, temp_min, temp_max, k_val, n_val);
        } catch (...) {
            ;
        }
    }
}

void StatusPanel::on_ext_spool_edit(wxCommandEvent &event)
{
    // update params
    if (!m_filament_setting_dlg) m_filament_setting_dlg = new AMSMaterialsSetting((wxWindow *) this, wxID_ANY);

    int  current_position_x = m_ams_control->GetScreenPosition().x;
    int  current_position_y = m_ams_control->GetScreenPosition().y - FromDIP(40);
    auto drect              = wxDisplay(GetParent()).GetGeometry().GetHeight() - FromDIP(50);
    current_position_y = current_position_y + m_filament_setting_dlg->GetSize().GetHeight() > drect ? drect - m_filament_setting_dlg->GetSize().GetHeight() : current_position_y;

    //cj_1
    long canInfoIndex = -1;
    event.GetString().ToLong(&canInfoIndex);

    int amsIndex = event.GetInt();
    if (canInfoIndex>=0 && canInfoIndex<=16) {
        curSelectSlotIndex = amsIndex * 4 + canInfoIndex;
        Caninfo can;
        if (canInfoIndex == 16) {
            can = m_ext_info[0].cans[0];
            curSelectSlotIndex = canInfoIndex;
        }
        else {

            int canIndexInAms = canInfoIndex % 4;
            can  = m_boxS[amsIndex].cans[canIndexInAms];
        }

        //y84
        m_filament_setting_dlg->slot_id = curSelectSlotIndex;
        
        m_filament_setting_dlg->Move(wxPoint(current_position_x, current_position_y));
		m_filament_setting_dlg->set_color(can.material_colour);

        //cj_1
        wxArrayString filamentNames; {
			for (auto filament : m_filamentConfig) {
				if (filament.name.empty())continue;
				filamentNames.Add(filament.name);
			}
        }
        m_filament_setting_dlg->setComboBoxData(filamentNames);
		
        for (auto filament : m_filamentConfig) {
            if (filament.filament_id == can.filament_id) {
                m_filament_setting_dlg->setMinMaxTemp(std::to_string(filament.minTemp), std::to_string(filament.maxTemp));
                wxString curComboBoxValue = "";
                curComboBoxValue = filament.name;
                m_filament_setting_dlg->setComboBoxValue(curComboBoxValue);
            }
        }


        m_filament_setting_dlg->Show(true);
        m_filament_setting_dlg->ShowModal();
    }
    
 
    if (obj) {
        m_filament_setting_dlg->obj = obj;

        int ams_id  = event.GetInt();
        int slot_id = event.GetString().IsEmpty() ? 0 : std::stoi(event.GetString().ToStdString());

        m_filament_setting_dlg->ams_id  = ams_id;
        m_filament_setting_dlg->slot_id = slot_id;
        int nozzle_index                = ams_id == VIRTUAL_TRAY_MAIN_ID ? 0 : 1;

        try {
            std::string sn_number;
            std::string filament;
            std::string temp_max;
            std::string temp_min;
            wxString    k_val;
            wxString    n_val;
            k_val                                   = wxString::Format("%.3f", obj->vt_slot[nozzle_index].k);
            n_val                                   = wxString::Format("%.3f", obj->vt_slot[nozzle_index].n);
            wxColor color                           = DevAmsTray::decode_color(obj->vt_slot[nozzle_index].color);
            m_filament_setting_dlg->ams_filament_id = obj->vt_slot[nozzle_index].setting_id;

            std::vector<wxColour> cols;
            for (auto col : obj->vt_slot[nozzle_index].cols) { cols.push_back(DevAmsTray::decode_color(col)); }
            m_filament_setting_dlg->set_ctype(obj->vt_slot[nozzle_index].ctype);

            if (m_filament_setting_dlg->ams_filament_id.empty()) {
                m_filament_setting_dlg->set_empty_color(color);
            } else {
                m_filament_setting_dlg->set_color(color);
                m_filament_setting_dlg->set_colors(cols);
            }

            m_filament_setting_dlg->m_is_third = !DevFilaSystem::IsQDT_Filament(obj->vt_slot[nozzle_index].tag_uid);
            if (!m_filament_setting_dlg->m_is_third) {
                sn_number = obj->vt_slot[nozzle_index].uuid;
                filament  = obj->vt_slot[nozzle_index].sub_brands;
                temp_max  = obj->vt_slot[nozzle_index].nozzle_temp_max;
                temp_min  = obj->vt_slot[nozzle_index].nozzle_temp_min;
            }

            m_filament_setting_dlg->Move(wxPoint(current_position_x, current_position_y));
            m_filament_setting_dlg->Popup(filament, sn_number, temp_min, temp_max, k_val, n_val);
        } catch (...) {
            ;
        }
    }
}

void StatusPanel::on_ams_refresh_rfid(wxCommandEvent &event)
{
//cj_1
    event.Skip();

    if (obj) {
        // std::string curr_ams_id = m_ams_control->GetCurentAms();
        if (event.GetInt() < 0 || event.GetInt() > VIRTUAL_TRAY_MAIN_ID) { return; }
        std::string curr_ams_id = std::to_string(event.GetInt());
        // do not support refresh rfid for VIRTUAL_TRAY_MAIN_ID
        if (curr_ams_id.compare(std::to_string(VIRTUAL_TRAY_MAIN_ID)) == 0) { return; }
        std::string curr_can_id = event.GetString().ToStdString();

        std::map<std::string, DevAms *>::iterator it = obj->GetFilaSystem()->GetAmsList().find(curr_ams_id);
        if (it == obj->GetFilaSystem()->GetAmsList().end()) {
            // BOOST_LOG_TRIVIAL(trace) << "ams: find " << curr_ams_id << " failed";
            return;
        }
        auto slot_it = it->second->GetTrays().find(curr_can_id);
        if (slot_it == it->second->GetTrays().end()) {
            // BOOST_LOG_TRIVIAL(trace) << "ams: find " << curr_can_id << " failed";
            return;
        }

        auto has_filament_at_extruder = false;
        auto use_new_command          = false;

        if (obj->is_enable_np || obj->is_enable_ams_np) {
            use_new_command = true;
            auto current_extruder_id = it->second->GetCurrentExtruderId();
            if (current_extruder_id.has_value()) {
                has_filament_at_extruder = obj->GetExtderSystem()->HasFilamentInExt(current_extruder_id.value());
            }
        } else {
            has_filament_at_extruder = obj->is_filament_at_extruder();
        }

        if (has_filament_at_extruder) {
            MessageDialog msg_dlg(nullptr, _L("Cannot read filament info: the filament is loaded to the toolhead, please unload the filament and try again."), wxEmptyString,
                                  wxICON_WARNING | wxYES);
            msg_dlg.ShowModal();
            return;
        }

        try {
            if (!use_new_command) {
                int tray_index = atoi(curr_ams_id.c_str()) * 4 + atoi(slot_it->second->id.c_str());
                obj->command_ams_refresh_rfid(std::to_string(tray_index));
            }

            if (use_new_command) { obj->command_ams_refresh_rfid2(stoi(curr_ams_id), stoi(curr_can_id)); }

        } catch (...) {
            ;
        }
    }
}

void StatusPanel::on_ams_selected(wxCommandEvent &event)
{
//cj_1
    std::string slotId = event.GetString().ToStdString();
	long canInfoIndex = -1;
	event.GetString().ToLong(&canInfoIndex); 
    int amsIndex = event.GetInt();
    if (canInfoIndex >= 0 && canInfoIndex <= 16) {
        curSelectSlotIndex = amsIndex*4+canInfoIndex;
		Caninfo can;
		if (canInfoIndex == 16) {
			can = m_ext_info[0].cans[0];
            curSelectSlotIndex = canInfoIndex;
			m_ams_control->EnableLoadFilamentBtn(false, "", "", "");
			m_ams_control->EnableUnLoadFilamentBtn(false, "", "", "");
            //cj_3
            m_ams_control->EnableEjectFilamentBtn(false, "", "", "");
			return;
		}
		else {


			int canIndexInAms = canInfoIndex % 4;
			can = m_boxS[amsIndex].cans[canIndexInAms];
		}
        if (can.material_state == AMSCanType::AMS_CAN_TYPE_EMPTY) {
			m_ams_control->EnableLoadFilamentBtn(false, "", "", "");
			m_ams_control->EnableUnLoadFilamentBtn(false, "", "", "");
            //cj_3
            m_ams_control->EnableEjectFilamentBtn(false, "", "", "");
            return;
        }


        if (m_curSlotSync == canInfoIndex) {
            m_ams_control->EnableLoadFilamentBtn(false, "", "", "");
            m_ams_control->EnableUnLoadFilamentBtn(true, "", "", "");
            //cj_3
            m_ams_control->EnableEjectFilamentBtn(true, "", "", "");
        }
        else {
            m_ams_control->EnableLoadFilamentBtn(true, "", "", "");
            m_ams_control->EnableUnLoadFilamentBtn(false, "", "", "");
            //cj_3
            m_ams_control->EnableEjectFilamentBtn(true, "", "", "");
        }

    }
    return;
//cj_1

    if (obj) {
        std::string curr_ams_id          = m_ams_control->GetCurentAms();
        std::string curr_selected_ams_id = std::to_string(event.GetInt());

        if (curr_ams_id.compare(std::to_string(VIRTUAL_TRAY_MAIN_ID)) == 0) {
            return;
        } else {
            std::string                               curr_can_id = event.GetString().ToStdString();
            std::map<std::string, DevAms *>::iterator it          = obj->GetFilaSystem()->GetAmsList().find(curr_ams_id);
            if (it == obj->GetFilaSystem()->GetAmsList().end()) {
                // BOOST_LOG_TRIVIAL(trace) << "ams: find " << curr_ams_id << " failed";
                return;
            }
            auto tray_it = it->second->GetTrays().find(curr_can_id);
            if (tray_it == it->second->GetTrays().end()) {
                // BOOST_LOG_TRIVIAL(trace) << "ams: find " << curr_can_id << " failed";
                return;
            }
            try {
                int tray_index = atoi(curr_ams_id.c_str()) * 4 + atoi(tray_it->second->id.c_str());
                obj->command_ams_select_tray(std::to_string(tray_index));
            } catch (...) {
                ;
            }
        }
    }
}

void StatusPanel::on_ams_guide(wxCommandEvent &event)
{
    wxString ams_wiki_url;
    if (m_ams_control && m_ams_control->m_is_none_ams_mode == DevAmsType::AMS) {
        ams_wiki_url = "https://wiki.qidi3d.com/en/QIDIBOX";
    } else if (m_ams_control && m_ams_control->m_is_none_ams_mode == DevAmsType::AMS_LITE) {
        ams_wiki_url = "https://wiki.qidi3d.com/en/QIDIBOX";
    } else {
        ams_wiki_url = "https://wiki.qidi3d.com/en/QIDIBOX";
    }

    wxLaunchDefaultBrowser(ams_wiki_url);
}

void StatusPanel::on_ams_retry(wxCommandEvent &event)
{
    BOOST_LOG_TRIVIAL(info) << "on_ams_retry";
    if (obj) { obj->command_ams_control("resume"); }
}

void StatusPanel::on_fan_changed(wxCommandEvent &event)
{
    auto type  = event.GetInt();
    auto speed = atoi(event.GetString().c_str());
    set_hold_count(this->m_switch_cham_fan_timeout);
}

void StatusPanel::on_cham_temp_kill_focus(wxFocusEvent &event)
{
    event.Skip();
    cham_temp_input = false;
}

void StatusPanel::on_cham_temp_set_focus(wxFocusEvent &event)
{
    event.Skip();
    cham_temp_input = true;
}

void StatusPanel::on_bed_temp_kill_focus(wxFocusEvent &event)
{
    event.Skip();
    bed_temp_input = false;
}

void StatusPanel::on_bed_temp_set_focus(wxFocusEvent &event)
{
    event.Skip();
    bed_temp_input = true;
}

void StatusPanel::on_nozzle_temp_kill_focus(wxFocusEvent &event)
{
    event.Skip();
    nozzle_temp_input = false;
}

void StatusPanel::on_nozzle_temp_set_focus(wxFocusEvent &event)
{
    event.Skip();
    nozzle_temp_input = true;
}

void StatusPanel::on_switch_speed(wxCommandEvent &event)
{
    auto now = boost::posix_time::microsec_clock::universal_time();
    if ((now - speed_dismiss_time).total_milliseconds() < 200) {
        speed_dismiss_time = now - boost::posix_time::seconds(1);
        return;
    }
#if __WXOSX__
    // MacOS has focus problem
    PopupWindow *popUp = new PopupWindow(nullptr);
#else
    PopupWindow *popUp = new PopupWindow(m_switch_speed);
#endif
#ifdef __WXMSW__
    popUp->BindUnfocusEvent();
#endif
    popUp->SetBackgroundColour(StateColor::darkModeColorFor(0xeeeeee));
    StepCtrl *step  = new StepCtrl(popUp, wxID_ANY);
    //cj_3
    step->SetHint(_L("Only adjustable while printing or paused."));
    wxSizer  *sizer = new wxBoxSizer(wxHORIZONTAL);
    sizer->Add(step, 1, wxEXPAND, 0);
    popUp->SetSizer(sizer);
    auto em = em_unit(this);
    //cj_3
    popUp->SetSize(em * 36, em * 10);
    step->AppendItem(_L("Silent"), "");
    step->AppendItem(_L("Standard"), "");
    step->AppendItem(_L("Sport"), "");
    step->AppendItem(_L("Ludicrous"), "");

    int selected_item = 1;
    if (obj) {
        int speed_lvl_idx = static_cast<int>(obj->GetPrintingSpeedLevel()) - 1;
        if (speed_lvl_idx >= 0 && speed_lvl_idx < 4) { selected_item = speed_lvl_idx; }
    } else {
        int speed_lvl_idx = speed_lvl - 1;
        if (speed_lvl_idx >= 0 && speed_lvl_idx < 4) { selected_item = speed_lvl_idx; }
    }
    step->SelectItem(selected_item);
    //cj_3
    // Popup stays open for viewing; StepCtrl only accepts drag / step change while printing or paused.
    step->Enable(m_allow_print_speed_control);

    step->Bind(EVT_STEP_CHANGED, [this](auto &e) {
        //cj_3
        if (!m_allow_print_speed_control)
            return;
        const int idx = e.GetInt();
        if (idx < 0 || idx > 3)
            return;
        const int pct = k_print_speed_percents[idx];
        this->speed_lvl = idx + 1;
        set_hold_count(this->speed_lvl_timeout);
        wxCommandEvent ev(EVTSET_PRINT_SPEED);
        ev.SetInt(pct);
        ev.SetString("value");
        wxPostEvent(this, ev);
    });
    popUp->Bind(wxEVT_SHOW, [this, popUp](auto &e) {
        if (!e.IsShown()) {
            popUp->Destroy();
            speed_dismiss_time = boost::posix_time::microsec_clock::universal_time();
        }
    });

    wxPoint pos = m_switch_speed->ClientToScreen(wxPoint(0, -6));
    popUp->Position(pos, {0, m_switch_speed->GetSize().y + 12});
    popUp->Popup();
}

void StatusPanel::on_printing_fan_switch(wxCommandEvent &event)
{
    /* if (!obj) return;

     bool value = m_switch_printing_fan->GetValue();

     if (value) {
         obj->command_control_fan(MachineObject::FanType::BIG_COOLING_FAN, true);
         m_switch_printing_fan->SetValue(true);
         set_hold_count(this->m_switch_printing_fan_timeout);
     } else {
         obj->command_control_fan(MachineObject::FanType::BIG_COOLING_FAN, false);
         m_switch_printing_fan->SetValue(false);
         set_hold_count(this->m_switch_printing_fan_timeout);
     }*/
}

void StatusPanel::on_nozzle_fan_switch(wxCommandEvent &event)
{
//cj_1
    {
        if (m_fan_control_popup) {
            m_fan_control_popup->Destroy();
            m_fan_control_popup = nullptr;
        }
        AirDuctData fanData;
        AirMode airmode; {
            airmode.id = 0;
            airmode.ctrl.push_back(1);
            airmode.ctrl.push_back(2);
            airmode.ctrl.push_back(3);
            airmode.ctrl.push_back(4);
            airmode.off.push_back(6);
        }
        for (int i = 1; i < 7; ++i) {
            if (i == 4 || i == 5) {
                continue;
            }
			AirParts partData; {
				partData.id = i;
			}
            fanData.parts.push_back(partData);
        }
        
		fanData.modes[0] = airmode;
        fanData.m_sub_mode = 0;
        m_fan_control_popup = new FanControlPopupNew(this, obj, fanData);
		for (auto it : m_fan_speeds) {
			m_fan_control_popup->update_fan_data(it.first, it.second);
		}
        //cj_3
        if (wxGetApp().qdsdevmanager) {
            if (auto d = wxGetApp().qdsdevmanager->getSelectedDevice()) {
                m_fan_control_popup->sync_polar_cooler_from_device(d->m_polar_cooler.load());
            }
        }
        auto pos = m_switch_fan->GetScreenPosition();
        pos.y = pos.y + m_switch_fan->GetSize().y;

        int display_idx = wxDisplay::GetFromWindow(this);
        auto display = wxDisplay(display_idx).GetClientArea();


        wxSize screenSize = wxSize(display.GetWidth(), display.GetHeight());
        wxSize fan_popup_size = m_fan_control_popup->GetSize();

        pos.x -= FromDIP(150);
        pos.y -= FromDIP(20);
        if (screenSize.y - fan_popup_size.y < FromDIP(300)) {
            pos.y = (screenSize.y - fan_popup_size.y) / 2;
        }

        m_fan_control_popup->SetPosition(pos);
        m_fan_control_popup->ShowModal();

        return;
    }

		

        auto pos = m_switch_fan->GetScreenPosition();
        pos.y = pos.y + m_switch_fan->GetSize().y;

        int display_idx = wxDisplay::GetFromWindow(this);
        auto display = wxDisplay(display_idx).GetClientArea();


        wxSize screenSize = wxSize(display.GetWidth(), display.GetHeight());
        wxSize fan_popup_size = m_fan_control_popup->GetSize();

        pos.x -= FromDIP(150);
        pos.y -= FromDIP(20);
        if (screenSize.y - fan_popup_size.y < FromDIP(300)) {
            pos.y = (screenSize.y - fan_popup_size.y) / 2;
        }

        m_fan_control_popup->SetPosition(pos);
        m_fan_control_popup->ShowModal();

        return;
//cj_1

    //y76
    //if (!obj) { return; }
    //if (obj->GetFan()->GetAirDuctData().modes.empty()) { obj->GetFan()->converse_to_duct(true, obj->GetFan()->GetSupportAuxFanData(), obj->GetFan()->GetSupportChamberFan()); }

    //m_fan_control_popup = new FanControlPopupNew(this, obj, obj->GetFan()->GetAirDuctData());

    //auto pos = m_switch_fan->GetScreenPosition();
    //pos.y    = pos.y + m_switch_fan->GetSize().y;

    //int  display_idx = wxDisplay::GetFromWindow(this);
    //auto display     = wxDisplay(display_idx).GetClientArea();

    //wxSize screenSize     = wxSize(display.GetWidth(), display.GetHeight());
    //wxSize fan_popup_size = m_fan_control_popup->GetSize();

    //pos.x -= FromDIP(150);
    //pos.y -= FromDIP(20);
    //if (screenSize.y - fan_popup_size.y < FromDIP(300)) { pos.y = (screenSize.y - fan_popup_size.y) / 2; }

    //m_fan_control_popup->SetPosition(pos);
    //m_fan_control_popup->ShowModal();
}
void StatusPanel::on_lamp_switch(wxCommandEvent &event)
{
//cj_1
	// Maker control signal EVTSET_HEATERBED_TEMPERATURE
	bool value1 = m_switch_lamp->GetValue();
	wxCommandEvent event1(EVTSET_CASE_LIGHT);
    event1.SetInt(value1);
    event1.SetString("enable");
	wxPostEvent(this, event1);

    if (!obj) return;

    bool value = m_switch_lamp->GetValue();

    if (value) {
        m_switch_lamp->SetValue(true);
        // do not update when timeout > 0
        set_hold_count(this->m_switch_lamp_timeout);
        obj->GetLamp()->CtrlSetChamberLight(DevLamp::LIGHT_EFFECT_ON);
    } else {
        if (obj->GetLamp()->HasLampCloseRecheck()) {
            MessageDialog msg_dlg(nullptr,
                                  _L("Turning off the lights during the task will cause the failure of AI monitoring, like spaghetti detection. Please choose carefully."),
                                  wxEmptyString, wxICON_WARNING | wxOK | wxNO);
            msg_dlg.SetButtonLabel(wxID_OK, _L("Keep it On"));
            msg_dlg.SetButtonLabel(wxID_NO, _L("Still turn it Off"));
            if (msg_dlg.ShowModal() != wxID_NO) { return; }
        }

        m_switch_lamp->SetValue(false);
        set_hold_count(this->m_switch_lamp_timeout);
        obj->GetLamp()->CtrlSetChamberLight(DevLamp::LIGHT_EFFECT_OFF);
    }
}

void StatusPanel::on_switch_vcamera(wxCommandEvent &event)
{
    // if (!obj) return;
    // bool value = m_recording_button->get_switch_status();
    // obj->command_ipcam_record(!value);
    m_media_play_ctrl->ToggleStream();
    show_vcamera = m_media_play_ctrl->IsStreaming();
    if (m_camera_popup) m_camera_popup->sync_vcamera_state(show_vcamera);
}

void StatusPanel::on_camera_enter(wxMouseEvent &event)
{
    if (obj) {
        if (m_camera_popup == nullptr) m_camera_popup = std::make_shared<CameraPopup>(this);
        m_camera_popup->check_func_supported(obj);
        m_camera_popup->sync_vcamera_state(show_vcamera);
        m_camera_popup->Bind(EVT_VCAMERA_SWITCH, &StatusPanel::on_switch_vcamera, this);
        m_camera_popup->Bind(EVT_SDCARD_ABSENT_HINT, [this](wxCommandEvent &e) {
            if (sdcard_hint_dlg == nullptr) {
                sdcard_hint_dlg = new SecondaryCheckDialog(this->GetParent(), wxID_ANY, _L("Warning"), SecondaryCheckDialog::ButtonStyle::ONLY_CONFIRM);
                sdcard_hint_dlg->update_text(_L("Can't start this without storage."));
            }
            sdcard_hint_dlg->on_show();
        });
        wxWindow *ctrl = (wxWindow *) event.GetEventObject();
        wxPoint   pos  = ctrl->ClientToScreen(wxPoint(0, 0));
        wxSize    sz   = ctrl->GetSize();
        pos.x += sz.x;
        pos.y += sz.y;
        m_camera_popup->SetPosition(pos);
        m_camera_popup->update(m_media_play_ctrl->IsStreaming());
        m_camera_popup->Popup();
    }
}

void StatusPanel::on_camera_leave(wxMouseEvent &event)
{
    if (obj && m_camera_popup) { m_camera_popup->Dismiss(); }
}

void StatusPanel::on_nozzle_selected(wxCommandEvent &event)
{
    if (obj) {
        /*Enable switch head while printing is paused STUDIO-9789*/
        if ((obj->is_in_printing() && !obj->is_in_printing_pause()) || obj->ams_status_main == AMS_STATUS_MAIN_FILAMENT_CHANGE) {
            MessageDialog dlg(nullptr, _L("The printer is busy on other print job"), _L("Error"), wxICON_WARNING | wxOK);
            dlg.ShowModal();
            return;
        }

        if (!obj->GetInfo()->IsFdmMode()) {
            MessageDialog dlg(nullptr, _L("Cannot switch extruder when the printer is not at FDM mode"), _L("Warning"), wxICON_WARNING | wxOK);
            dlg.ShowModal();
            return;
        }

        auto nozzle_id = event.GetInt();
        if (obj->GetCtrl()->command_select_extruder(nozzle_id) == 0) { return; }
    }

    m_nozzle_btn_panel->Enable();
}

void StatusPanel::on_show_print_options(wxCommandEvent &event)
{
    if (obj) {
        // Always show print options dialog for all machines
        if (print_options_dlg == nullptr) {
            print_options_dlg = new PrintOptionsDialog(this);
            print_options_dlg->update_machine_obj(obj);
            print_options_dlg->update_options(obj);
            print_options_dlg->ShowModal();
        } else {
            print_options_dlg->update_machine_obj(obj);
            print_options_dlg->update_options(obj);
            print_options_dlg->ShowModal();
        }
    }
}

void StatusPanel::on_show_safety_options(wxCommandEvent &event)
{
    if (obj) {
        std::string current_printer_type = obj->printer_type;
        bool        supports_safety      = DevPrinterConfigUtil::support_safety_options(current_printer_type);
        if (supports_safety) {
            if (safety_options_dlg == nullptr) {
                safety_options_dlg = new SafetyOptionsDialog(this);
                safety_options_dlg->update_machine_obj(obj);
                safety_options_dlg->update_options(obj);
                safety_options_dlg->ShowModal();
            } else {
                safety_options_dlg->update_machine_obj(obj);
                safety_options_dlg->update_options(obj);
                safety_options_dlg->ShowModal();
            }
        }
    }
}

void StatusPanel::on_show_parts_options(wxCommandEvent &event)
{
    if (obj) {
        if (print_parts_dlg == nullptr) {
            print_parts_dlg = new PrinterPartsDialog(this);
            print_parts_dlg->update_machine_obj(obj);
            print_parts_dlg->ShowModal();
        } else {
            print_parts_dlg->update_machine_obj(obj);
            print_parts_dlg->ShowModal();
        }
    }
}

void StatusPanel::update_printer_parts_options(MachineObject *obj_)
{
    if (obj_) {
        if (print_parts_dlg && print_parts_dlg->IsShown()) {
            print_parts_dlg->update_machine_obj(obj_);
            print_parts_dlg->UpdateNozzleInfo();
        }
    }
}

//cj_1
void StatusPanel::postEventValueAndEnable(wxEventType eventType, int value, std::string valueType)
{
	wxCommandEvent event(eventType);
    event.SetInt(value);
    event.SetString(valueType);
	wxPostEvent(this, event);
}

// cj_1
bool StatusPanel::judgeAxis()
{
    long nozzleTemp = 0;
    m_tempCtrl_nozzle->GetLabel().ToLong(&nozzleTemp);

    if (nozzleTemp < 170) {
		MessageDialog msg_dlg(nullptr, _L("Please heat the nozzle to above 170 degree before loading or unloading filament."),
			wxEmptyString,   wxOK);
        msg_dlg.ShowModal();
        return false;
    }
    return true;
}

void StatusPanel::on_start_calibration(wxCommandEvent &event)
{
    if (obj) {
        if (calibration_dlg == nullptr) {
            calibration_dlg = new CalibrationDialog();
            calibration_dlg->update_machine_obj(obj);
            calibration_dlg->update_cali(obj);
            calibration_dlg->ShowModal();
        } else {
            calibration_dlg->update_machine_obj(obj);
            calibration_dlg->update_cali(obj);
            calibration_dlg->ShowModal();
        }
    }
}

//cj_1
void StatusPanel::on_selected_type(wxCommandEvent& event)
{
    wxString typeNameAddVendor = event.GetString();
    wxString typeName = "";
    if (typeNameAddVendor.find(" ") != std::string::npos) {
        typeName = typeNameAddVendor.substr(typeNameAddVendor.find(" ") + 1);
    }
    
    if (typeName.IsEmpty()) {
        return;
    }
	for (auto filament : m_filamentConfig) {
		if (filament.name == typeName) {
			m_filament_setting_dlg->setMinMaxTemp(std::to_string(filament.minTemp), std::to_string(filament.maxTemp));
		}
	}
}

void StatusPanel::print_model_for_storage_path(const wxString& storage_path)
{
    Slic3r::DynamicPrintConfig config;
    Slic3r::Model              model;
    Slic3r::PlateDataPtrs      plate_data_list;
    std::string file_path = "";
    std::string file_name;
    std::string file_extension;

    auto qdsdev = wxGetApp().qdsdevmanager;
    auto obj    = qdsdev->getSelectedDevice();
    if (!obj)
        return;

    std::vector<GCodeFileInfo> file_infos;
    {
        std::lock_guard<std::mutex> lock(obj->m_file_info_mtx);
        file_infos = obj->file_info;
    }

    std::string selected_items_name = into_u8(storage_path);
    std::vector<QDSPlateInfo> plates_info;

    for (auto file_info : file_infos) {
        if (file_info.file_name == selected_items_name) {
            file_extension = file_info.extension;
            file_name      = file_info.file_name;
            file_path      = file_info.file_path;
            plates_info    = file_info.plates;
            break;
        }
    }

    if (file_extension != ".3mf") {
        PrintHostJob upload_job(obj->m_ip, obj->m_ip);
        std::string send_api = "printer/print/start";
        std::string send_msg = "{\"filename\":\"" + file_name + "\"}";
        bool        success  = upload_job.printhost->send_msg_to_printer(send_api, send_msg);
        if (success) {
            GUI::MessageDialog msgdialog(nullptr, _L("Print command sent successfully."), "", wxOK);
            msgdialog.ShowModal();
        } else {
            GUI::MessageDialog msgdialog(nullptr, _L("Print command sent successfully."), "", wxOK);
            msgdialog.ShowModal();
        }
        return;
    }

    plate_data_list.reserve(plates_info.size());
    for (unsigned int i = 0; i < plates_info.size(); i++) {
        PlateData* plate = new PlateData();
        plate->plate_index     = std::stoi(plates_info[i].index);
        plate->gcode_weight    = plates_info[i].filament_weight;
        plate->nozzle_diameters = plates_info[i].nozzle_diameter;
        plate->gcode_prediction = plates_info[i].print_time;
        plate->gcode_weight     = plates_info[i].filament_weight;
        plate->plate_thumbnail  = plates_info[i].thumbnailData;

        std::vector<FilamentInfo> slice_filaments_info;
        for (unsigned int j = 0; j < plates_info[i].filament_types.size(); j++) {
            FilamentInfo filament_info;
            filament_info.type  = plates_info[i].filament_types[j];
            filament_info.color = plates_info[i].filament_colours[j];
            filament_info.id    = std::stoi(plates_info[i].used_extruders[j]);
            slice_filaments_info.push_back(filament_info);
        }
        plate->slice_filaments_info = slice_filaments_info;

        std::vector<int> extruder_ids{};
        for (const auto& extruder : plates_info[i].used_extruders) {
            extruder_ids.push_back(std::stoi(extruder));
        }
        plate->filament_maps = extruder_ids;
        plate_data_list.push_back(plate);
    }
    int gcode_file_count = Slic3r::GUI::wxGetApp().plater()->update_print_required_data(config, model, plate_data_list, file_name, file_path);
    if (gcode_file_count > 0) {
        wxPostEvent(Slic3r::GUI::wxGetApp().plater(), SimpleEvent(EVT_PRINT_FROM_SDCARD_VIEW));
    } else {
        MessageDialog dlg(this, _L("The .gcode.3mf file contains no G-code data.Please slice it whth QIDI Studio and export a new .gcode.3mf file."), wxEmptyString, wxICON_WARNING | wxOK);
        dlg.ShowModal();
    }
}

void StatusPanel::remove_model_row_by_storage_path(const wxString& path)
{
    if (m_model_panel)
        m_model_panel->RemoveItemByStoragePath(path);
}

void StatusPanel::refresh_model_file_local_exist_state()
{
    if (m_model_panel)
        m_model_panel->refresh_local_exist_flags_from_disk();
}

//cj_3
void StatusPanel::refresh_timelapse_local_exist_state()
{
    if (m_timelapse_host)
        m_timelapse_host->GetFileList()->refresh_local_exist_flags_from_disk();
}

void StatusPanel::begin_model_file_download_ui(const wxString& storage_path, const std::string& task_id)
{
    if (m_model_panel)
        m_model_panel->begin_file_download_for_path(storage_path, task_id);
    //cj_3
    // When no matching row exists, AfterRowDownloadUiChanged is not called; keep toolbar in sync.
    sync_model_file_toolbar(0);
}

void StatusPanel::set_model_file_download_progress(const wxString& storage_path, float fraction01)
{
    if (m_model_panel)
        m_model_panel->set_download_progress_for_path(storage_path, fraction01);
}

void StatusPanel::end_model_file_download_ui(const wxString& storage_path, bool failed)
{
    if (m_model_panel)
        m_model_panel->end_file_download_for_path(storage_path, failed);
    //cj_3
    // When no matching row exists, AfterRowDownloadUiChanged is not called; keep toolbar in sync.
    sync_model_file_toolbar(0);
}

//cj_3
std::vector<TimelapseFileItem*> StatusPanel::getTimelapseSelectItems()
{
    if (m_timelapse_host != nullptr)
        return m_timelapse_host->GetFileList()->GetSelectedItems();
    return std::vector<TimelapseFileItem*>();
}

//cj_4
TimelapseFileItem* StatusPanel::find_timelapse_item_by_name(const wxString& name)
{
    if (!m_timelapse_host)
        return nullptr;
    return m_timelapse_host->GetFileList()->FindItemByName(name);
}

//cj_3
void StatusPanel::removeSelectTimelapseItems()
{
    if (m_timelapse_host != nullptr)
        m_timelapse_host->GetFileList()->RemoveSelectedItems();
}

//cj_3
void StatusPanel::remove_timelapse_file_rows(const std::vector<TimelapseFileItem*>& rows)
{
    if (m_timelapse_host != nullptr)
        m_timelapse_host->GetFileList()->RemoveItems(rows);
}

void StatusPanel::after_timelapse_tab_shown()
{
 
}

//cj_3
void StatusPanel::clear_timelapse_file_list()
{
    if (m_timelapse_host == nullptr)
        return;
    m_timelapse_host->GetFileList()->ClearAll();
    m_timelapse_host->GetFileList()->Refresh();
    const wxColour k_tool_disabled(196, 196, 196);
    if (m_timelapse_delete_btn) {
        m_timelapse_delete_btn->Enable(false);
        m_timelapse_delete_btn->SetToolBg(k_tool_disabled);
    }
    //cj_4
    sync_timelapse_file_toolbar(0);
}

//cj_3 y83
void StatusPanel::add_timelapse_file_item(const TimelapseFileInfo& timelapse_info)
{
    if (m_timelapse_host == nullptr)
        return;
	
    //cj_3 y83
    const wxBitmap placeholder = ScalableBitmap(this, "monitor_placeholder", 18).bmp();
    m_timelapse_host->GetFileList()->AddItem(
        from_u8(timelapse_info.file_name),
        placeholder,
        from_u8(timelapse_info.file_size),
        from_u8(timelapse_info.modified_time));

    // Use P2P-fetched thumbnail data if available
    if (!timelapse_info.thumbnailData.pixels.empty()) {
        wxMemoryInputStream stream(timelapse_info.thumbnailData.pixels.data(),
                                   timelapse_info.thumbnailData.pixels.size());
        wxImage image(stream, wxBITMAP_TYPE_JPEG);
        if (image.IsOk()) {
            const int thumb_px = FromDIP(18);
            wxImage resized = image.Scale(thumb_px, thumb_px, wxIMAGE_QUALITY_HIGH);
            m_timelapse_host->GetFileList()->UpdateItemThumbnail(from_u8(timelapse_info.file_name), wxBitmap(resized));
            m_timelapse_host->GetFileList()->Refresh();
            BOOST_LOG_TRIVIAL(trace) << "StatusPanel: use P2P timelapse thumbnail for "
                                     << timelapse_info.file_name;
        }
    } else if (!timelapse_info.thumb_url.empty()) {
        DownloadManager::getInstance().downloadThumbnail(
            timelapse_info.thumb_url,
            timelapse_info.file_name,
            [this](ThumbnailResult result) {
                if (!result.success || m_timelapse_host == nullptr)
                    return;
                wxMemoryInputStream stream(result.png_data.data(), result.png_data.size());
                wxImage image(stream, wxBITMAP_TYPE_JPEG);
                if (!image.IsOk())
                    return;
                //cj_3
                // Stretch to list thumb cell (18x18 DIP); do not preserve aspect ratio.
                const int thumb_px = FromDIP(18);
                wxImage resized = image.Scale(thumb_px, thumb_px, wxIMAGE_QUALITY_HIGH);
                m_timelapse_host->GetFileList()->UpdateItemThumbnail(from_u8(result.file_name), wxBitmap(resized));
                m_timelapse_host->GetFileList()->Refresh();
            });
    }

    m_timelapse_host->GetFileList()->Refresh();
}

void StatusPanel::fill_timelapse_test_data()
{

}

//cj_3
//cj_4
void StatusPanel::on_timelapse_request_delete_ui(wxCommandEvent& event)
{
    wxCommandEvent e(EVT_TIMELAPSE_DELETE_UI);
    e.SetString(event.GetString());
    wxPostEvent(this, e);
}

void StatusPanel::on_del_timelapse(wxCommandEvent& event)
{
    boost::ignore_unused(event);
    wxCommandEvent e(EVT_TIMELAPSE_DELETE_UI);
    wxPostEvent(this, e);
}


bool StatusPanel::is_stage_list_info_changed(MachineObject *obj)
{
    if (!obj) return true;

    if (last_stage_list_info.size() != obj->stage_list_info.size()) return true;

    for (int i = 0; i < last_stage_list_info.size(); i++) {
        if (last_stage_list_info[i] != obj->stage_list_info[i]) return true;
    }
    last_stage_list_info = obj->stage_list_info;
    return false;
}

void StatusPanel::set_default()
{
    // BOOST_LOG_TRIVIAL(trace) << "status_panel: set_default";
    close_camera_fullscreen();
    obj                           = nullptr;
    last_subtask                  = nullptr;
    last_tray_exist_bits          = -1;
    speed_lvl                     = 2;
    speed_lvl_timeout             = 0;
    m_switch_lamp_timeout         = 0;
    m_temp_nozzle_timeout         = 0;
    m_temp_nozzle_deputy_timeout  = 0;
    m_temp_bed_timeout            = 0;
    m_temp_chamber_timeout        = 0;
    m_switch_nozzle_fan_timeout   = 0;
    m_switch_printing_fan_timeout = 0;
    m_switch_cham_fan_timeout     = 0;
    reset_printing_values();

    m_bitmap_timelapse_img->Hide();
    m_bitmap_recording_img->Hide();
    m_bitmap_vcamera_img->Hide();

    m_setting_button->Show();

    m_tempCtrl_chamber->Show();

//cj_1
    m_options_btn->Hide();
    m_safety_btn->Hide();
    m_parts_btn->Hide();

    if (m_panel_control_title) {
        m_panel_control_title->Layout();
        m_panel_control_title->Refresh();
    }

    reset_temp_misc_control();
    m_extruder_switching_status->Hide();
    m_ams_control->Hide();
    m_ams_control_box->Hide();
    m_ams_control->Reset();
    m_ams_rack_switch->updateState("left");
    m_ams_rack_switch->Hide();
    m_panel_nozzle_rack->Hide();
    m_scale_panel->Hide();
    m_filament_load_box->Hide();
    m_filament_step->Hide();
    error_info_reset();
#ifndef __WXGTK__
    SetFocus();
#endif
}

void StatusPanel::show_status(int status)
{
    if (last_status == status) return;
    last_status = status;

    if (((status & (int) MonitorStatus::MONITOR_DISCONNECTED) != 0) || ((status & (int) MonitorStatus::MONITOR_DISCONNECTED_SERVER) != 0) ||
        ((status & (int) MonitorStatus::MONITOR_CONNECTING) != 0) || ((status & (int) MonitorStatus::MONITOR_NO_PRINTER) != 0)) {
        show_printing_status(false, false);
        m_calibration_btn->Disable();
        m_options_btn->Disable();
        m_safety_btn->Disable();
        m_parts_btn->Disable();
        m_panel_monitoring_title->Disable();
    } else if ((status & (int) MonitorStatus::MONITOR_NORMAL) != 0) {
        show_printing_status(true, true);
        m_calibration_btn->Disable();
        m_options_btn->Enable();
        m_safety_btn->Enable();
        m_parts_btn->Enable();
        m_panel_monitoring_title->Enable();
    }
}

void StatusPanel::set_hold_count(int &count) { count = COMMAND_TIMEOUT; }

void StatusPanel::rescale_camera_icons()
{
    if (!GetParent() || IsBeingDeleted()) return;
    if (!m_setting_button || !m_media_play_ctrl || !m_bitmap_vcamera_img || !m_bitmap_sdcard_img || !m_bitmap_recording_img || !m_bitmap_timelapse_img) return;

    //m_setting_button->msw_rescale();
    if (m_camera_fullscreen_button) m_camera_fullscreen_button->msw_rescale();

    m_bitmap_sdcard_state_abnormal = ScalableBitmap(this, wxGetApp().dark_mode() ? "sdcard_state_abnormal_dark" : "sdcard_state_abnormal", 20);
    m_bitmap_sdcard_state_normal   = ScalableBitmap(this, wxGetApp().dark_mode() ? "sdcard_state_normal_dark" : "sdcard_state_normal", 20);
    m_bitmap_sdcard_state_no       = ScalableBitmap(this, wxGetApp().dark_mode() ? "sdcard_state_no_dark" : "sdcard_state_no", 20);
    m_bitmap_recording_on          = ScalableBitmap(this, wxGetApp().dark_mode() ? "monitor_recording_on_dark" : "monitor_recording_on", 20);
    m_bitmap_recording_off         = ScalableBitmap(this, wxGetApp().dark_mode() ? "monitor_recording_off_dark" : "monitor_recording_off", 20);
    m_bitmap_timelapse_on          = ScalableBitmap(this, wxGetApp().dark_mode() ? "monitor_timelapse_on_dark" : "monitor_timelapse_on", 20);
    m_bitmap_timelapse_off         = ScalableBitmap(this, wxGetApp().dark_mode() ? "monitor_timelapse_off_dark" : "monitor_timelapse_off", 20);
    m_bitmap_vcamera_on            = ScalableBitmap(this, wxGetApp().dark_mode() ? "monitor_vcamera_on_dark" : "monitor_vcamera_on", 20);
    m_bitmap_vcamera_off           = ScalableBitmap(this, wxGetApp().dark_mode() ? "monitor_vcamera_off_dark" : "monitor_vcamera_off", 20);

    if (m_media_play_ctrl->IsStreaming()) {
        m_bitmap_vcamera_img->SetBitmap(m_bitmap_vcamera_on.bmp());
    } else {
        m_bitmap_vcamera_img->SetBitmap(m_bitmap_vcamera_off.bmp());
    }

    if (!obj) return;

    if (obj->GetStorage()->get_sdcard_state() == DevStorage::SdcardState::NO_SDCARD) {
        m_bitmap_sdcard_img->SetBitmap(m_bitmap_sdcard_state_no.bmp());
    } else if (obj->GetStorage()->get_sdcard_state() == DevStorage::SdcardState::HAS_SDCARD_NORMAL) {
        m_bitmap_sdcard_img->SetBitmap(m_bitmap_sdcard_state_normal.bmp());
    } else if (obj->GetStorage()->get_sdcard_state() == DevStorage::SdcardState::HAS_SDCARD_ABNORMAL) {
        m_bitmap_sdcard_img->SetBitmap(m_bitmap_sdcard_state_abnormal.bmp());
    } else {
        m_bitmap_sdcard_img->SetBitmap(m_bitmap_sdcard_state_normal.bmp());
    }

    if (obj->is_recording()) {
        m_bitmap_recording_img->SetBitmap(m_bitmap_recording_on.bmp());
    } else {
        m_bitmap_recording_img->SetBitmap(m_bitmap_recording_off.bmp());
    }

    if (obj->is_timelapse()) {
        m_bitmap_timelapse_img->SetBitmap(m_bitmap_timelapse_on.bmp());
    } else {
        m_bitmap_timelapse_img->SetBitmap(m_bitmap_timelapse_off.bmp());
    }
}

void StatusPanel::on_sys_color_changed()
{
    m_project_task_panel->msw_rescale();
    m_bitmap_speed.msw_rescale();
    m_bitmap_speed_active.msw_rescale();
    m_switch_speed->SetImages(m_bitmap_speed, m_bitmap_speed);
    m_ams_control->msw_rescale();
    rescale_camera_icons();
}

void StatusPanel::msw_rescale()
{
    init_bitmaps();
    m_project_task_panel->init_bitmaps();
    m_project_task_panel->msw_rescale();
    m_panel_monitoring_title->SetSize(wxSize(-1, FromDIP(PAGE_TITLE_HEIGHT_DIP)));
    // m_staticText_monitoring->SetMinSize(wxSize(PAGE_TITLE_TEXT_WIDTH, PAGE_TITLE_HEIGHT));
    m_bmToggleBtn_timelapse->Rescale();
    m_panel_control_title->SetSize(wxSize(-1, FromDIP(CONTROL_TITLE_BAR_HEIGHT_DIP)));
    // m_staticText_control->SetMinSize(wxSize(-1, PAGE_TITLE_HEIGHT));
    const wxSize tab_btn_sz(FromDIP(CONTROL_TAB_BTN_WIDTH_DIP), FromDIP(CONTROL_TAB_BTN_HEIGHT_DIP));
    if (m_control_tab) {
        m_control_tab->SetFont(Label::Body_15);
        m_control_tab->SetMinSize(tab_btn_sz);
        m_control_tab->Rescale();
    }
    if (m_model_tab) {
        m_model_tab->SetFont(Label::Body_15);
        m_model_tab->SetMinSize(tab_btn_sz);
        m_model_tab->Rescale();
    }
    if (m_timelapse_tab) {
        m_timelapse_tab->SetFont(Label::Body_15);
        m_timelapse_tab->SetMinSize(tab_btn_sz);
        m_timelapse_tab->Rescale();
    }
    m_media_play_ctrl->msw_rescale();
    m_bpButton_xy->SetBitmap(m_bitmap_axis_home);
    m_bpButton_xy->SetMinSize(AXIS_MIN_SIZE);
    m_bpButton_xy->SetSize(AXIS_MIN_SIZE);
    m_temp_extruder_line->SetSize(wxSize(FromDIP(1), -1));
    update_extruder_status(obj);
    // m_bitmap_extruder_img->SetMinSize(EXTRUDER_IMAGE_SIZE);

    for (Button *btn : m_buttons) { btn->Rescale(); }
    init_scaled_buttons();

    m_bpButton_xy->Rescale();
    auto size = TEMP_CTRL_MIN_SIZE_ALIGN_ONE_ICON;
    if (obj && obj->GetExtderSystem()->GetTotalExtderCount() >= 2) size = TEMP_CTRL_MIN_SIZE_ALIGN_TWO_ICON;
    m_tempCtrl_nozzle->SetMinSize(size);
    m_tempCtrl_nozzle->Rescale();
    m_tempCtrl_nozzle_deputy->SetMinSize(size);
    m_tempCtrl_nozzle_deputy->Rescale();
    m_line_nozzle->SetSize(wxSize(-1, FromDIP(1)));
    m_tempCtrl_bed->SetMinSize(size);
    m_tempCtrl_bed->Rescale();
    m_tempCtrl_chamber->SetMinSize(size);
    m_tempCtrl_chamber->Rescale();

    for (int i = 0; i < m_extruder_book->GetPageCount(); i++) {
        ExtruderImage *ext_img = dynamic_cast<ExtruderImage *>(m_extruder_book->GetPage(i));
        if (ext_img) { ext_img->msw_rescale(); }
    }

    m_bitmap_speed.msw_rescale();
    m_bitmap_speed_active.msw_rescale();

    m_switch_speed->SetImages(m_bitmap_speed, m_bitmap_speed);
    m_switch_speed->SetMinSize(MISC_BUTTON_2FAN_SIZE);
    m_switch_speed->Rescale();
    m_switch_lamp->SetImages(m_bitmap_lamp_on, m_bitmap_lamp_off);
    m_switch_lamp->SetMinSize(MISC_BUTTON_2FAN_SIZE);
    m_switch_lamp->Rescale();
    /*m_switch_nozzle_fan->SetImages(m_bitmap_fan_on, m_bitmap_fan_off);
    m_switch_nozzle_fan->Rescale();
    m_switch_printing_fan->SetImages(m_bitmap_fan_on, m_bitmap_fan_off);
    m_switch_printing_fan->Rescale();
    m_switch_cham_fan->SetImages(m_bitmap_fan_on, m_bitmap_fan_off);
    m_switch_cham_fan->Rescale();*/

    m_switch_fan->SetImages(m_bitmap_fan_on, m_bitmap_fan_off);
    m_switch_fan->Rescale();
    if (m_fan_control_popup) { m_fan_control_popup->msw_rescale(); }

    // m_switch_fan->SetImages(m_bitmap_fan_on, m_bitmap_fan_off);
    // m_switch_fan->Rescale();

    m_bpButton_z_10->Rescale();
    m_bpButton_z_1->Rescale();
    m_bpButton_z_down_1->Rescale();
    m_bpButton_z_down_10->Rescale();
    m_extruder_switching_status->msw_rescale();

    m_ams_control->msw_rescale();
    m_panel_nozzle_rack->Rescale();
    // m_filament_step->Rescale();

    m_calibration_btn->SetMinSize(wxSize(-1, FromDIP(26)));
    m_calibration_btn->Rescale();

    m_options_btn->SetMinSize(wxSize(-1, FromDIP(26)));
    m_options_btn->Rescale();

    m_safety_btn->SetMinSize(wxSize(-1, FromDIP(26)));
    m_safety_btn->Rescale();

    m_parts_btn->SetMinSize(wxSize(-1, FromDIP(26)));
    m_parts_btn->Rescale();

    rescale_camera_icons();

    Layout();
    Refresh();
}

void StatusPanel::update_rack(MachineObject *obj)
{
    if (obj && obj->GetNozzleSystem()->GetNozzleRack()->IsSupported()) {
        m_ams_rack_switch->Show();
        m_panel_nozzle_rack->UpdateRackInfo(obj->GetNozzleSystem()->GetNozzleRack());
    } else {
        m_ams_rack_switch->Show(false);
        m_panel_nozzle_rack->Show(false);
    }
}

void StatusPanel::update_filament_loading_panel(MachineObject *obj)
{
    if (!obj) {
        show_filament_load_group(false);
        return;
    }

    bool ams_loading_state = false;
    auto ams_status_sub    = obj->ams_status_sub;

    if (obj->is_enable_np && obj->ams_status_main != AMS_STATUS_MAIN_COLD_PULL) {
        ams_loading_state = obj->GetExtderSystem()->IsBusyLoading();
    } else if (obj->ams_status_main == AMS_STATUS_MAIN_FILAMENT_CHANGE) {
        ams_loading_state = true;
    }

    if (ams_loading_state) {
        update_load_with_temp();

        const std::string &cur_ams_id  = obj->GetExtderSystem()->GetCurrentAmsId();
        const std::string &cur_tray_id = obj->GetExtderSystem()->GetCurrentSlotId();
        if (!cur_ams_id.empty() && !cur_tray_id.empty()) { m_filament_step->updateID(std::atoi(cur_ams_id.c_str()), std::atoi(cur_tray_id.c_str())); }

        auto loading_ext         = obj->GetExtderSystem()->GetLoadingExtder();
        auto tar                 = loading_ext ? loading_ext->GetSlotTarget() : DevAmsSlotInfo();
        bool busy_for_vt_loading = (tar.ams_id == std::to_string(VIRTUAL_TRAY_MAIN_ID) || tar.ams_id == std::to_string(VIRTUAL_TRAY_DEPUTY_ID)) && !obj->is_target_slot_unload();
        if (busy_for_vt_loading) {
            // wait to heat hotend
            if (ams_status_sub == 0x02) {
                m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_HEAT_NOZZLE, FilamentStepType::STEP_TYPE_VT_LOAD);
            } else if (ams_status_sub == 0x05) {
                m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_PUSH_NEW_FILAMENT, FilamentStepType::STEP_TYPE_VT_LOAD);
            } else if (ams_status_sub == 0x06) {
                m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_CONFIRM_EXTRUDED, FilamentStepType::STEP_TYPE_VT_LOAD);
            } else if (ams_status_sub == 0x07) {
                m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_PURGE_OLD_FILAMENT, FilamentStepType::STEP_TYPE_VT_LOAD);
            } else {
                m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_IDLE, FilamentStepType::STEP_TYPE_VT_LOAD);
                ams_loading_state = false;
            }
        } else {
            // wait to heat hotend
            if (ams_status_sub == 0x02) {
                if (!obj->is_target_slot_unload()) {
                    m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_HEAT_NOZZLE, FilamentStepType::STEP_TYPE_LOAD);
                } else {
                    m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_HEAT_NOZZLE, FilamentStepType::STEP_TYPE_UNLOAD);
                }
            } else if (ams_status_sub == 0x03) {
                if (!obj->is_target_slot_unload()) {
                    m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_CUT_FILAMENT, FilamentStepType::STEP_TYPE_LOAD);
                } else {
                    m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_CUT_FILAMENT, FilamentStepType::STEP_TYPE_UNLOAD);
                }
            } else if (ams_status_sub == 0x04) {
                if (!obj->is_target_slot_unload()) {
                    m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_PULL_CURR_FILAMENT, FilamentStepType::STEP_TYPE_LOAD);
                } else {
                    m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_PULL_CURR_FILAMENT, FilamentStepType::STEP_TYPE_UNLOAD);
                }
            } else if (ams_status_sub == 0x05) {
                if (!obj->is_target_slot_unload()) {
                    if (m_is_load_with_temp) {
                        m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_CUT_FILAMENT, FilamentStepType::STEP_TYPE_LOAD);
                    } else {
                        m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_PUSH_NEW_FILAMENT, FilamentStepType::STEP_TYPE_LOAD);
                    }

                } else {
                    m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_PUSH_NEW_FILAMENT, FilamentStepType::STEP_TYPE_UNLOAD);
                }
            } else if (ams_status_sub == 0x06) {
                if (!obj->is_target_slot_unload()) {
                    m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_PUSH_NEW_FILAMENT, FilamentStepType::STEP_TYPE_LOAD);
                } else {
                    m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_PUSH_NEW_FILAMENT, FilamentStepType::STEP_TYPE_UNLOAD);
                }
            } else if (ams_status_sub == 0x07) {
                if (!obj->is_target_slot_unload()) {
                    if (m_is_load_with_temp) {
                        m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_PULL_CURR_FILAMENT, FilamentStepType::STEP_TYPE_LOAD);
                    } else {
                        m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_PURGE_OLD_FILAMENT, FilamentStepType::STEP_TYPE_LOAD);
                    }
                } else {
                    m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_PURGE_OLD_FILAMENT, FilamentStepType::STEP_TYPE_UNLOAD);
                }
            } else if (ams_status_sub == 0x08) {
                if (!obj->is_target_slot_unload()) {
                    m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_CHECK_POSITION, FilamentStepType::STEP_TYPE_LOAD);
                } else {
                    m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_CHECK_POSITION, FilamentStepType::STEP_TYPE_UNLOAD);
                }
            } else if (ams_status_sub == 0x09) {
                // just wait
            } else if (ams_status_sub == 0x0B) {
                if (!obj->is_target_slot_unload()) {
                    m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_CHECK_POSITION, FilamentStepType::STEP_TYPE_LOAD);
                } else {
                    m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_CHECK_POSITION, FilamentStepType::STEP_TYPE_UNLOAD);
                }
            } else {
                m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_IDLE, FilamentStepType::STEP_TYPE_UNLOAD);
                ams_loading_state = false;
            }
        }
    } else if (obj->ams_status_main == AMS_STATUS_MAIN_ASSIST) {
        m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_IDLE, FilamentStepType::STEP_TYPE_LOAD);
        ams_loading_state = false;
    } else {
        m_filament_step->SetFilamentStep(obj, DevFilamentStep::STEP_IDLE, FilamentStepType::STEP_TYPE_LOAD);
        ams_loading_state = false;
    }

    show_filament_load_group(ams_loading_state);
}

ScoreDialog::ScoreDialog(wxWindow *parent, int design_id, std::string model_id, int profile_id, int rating_id, bool success_printed, int star_count)
    : DPIDialog(parent, wxID_ANY, _L("Rate the Print Profile"), wxDefaultPosition, wxDefaultSize, wxCAPTION | wxCLOSE_BOX | wxRESIZE_BORDER)
    , m_design_id(design_id)
    , m_model_id(model_id)
    , m_profile_id(profile_id)
    , m_star_count(star_count)
    , m_rating_id(rating_id)
    , m_success_printed(success_printed)
    , m_upload_status_code(StatusCode::CODE_NUMBER)
{
    m_tocken.reset(new int(0));

    wxBoxSizer *m_main_sizer = get_main_sizer();

    this->SetSizer(m_main_sizer);
    Fit();
    Layout();
    wxGetApp().UpdateDlgDarkUI(this);
}

ScoreDialog::ScoreDialog(wxWindow *parent, ScoreData *score_data)
    : DPIDialog(parent, wxID_ANY, _L("Rate the Print Profile"), wxDefaultPosition, wxDefaultSize, wxCAPTION | wxCLOSE_BOX | wxRESIZE_BORDER)
    , m_design_id(score_data->design_id)
    , m_rating_id(score_data->rating_id)
    , m_model_id(score_data->model_id)
    , m_profile_id(score_data->profile_id)
    , m_star_count(score_data->star_count)
    , m_success_printed(score_data->success_printed)
    , m_upload_status_code(StatusCode::CODE_NUMBER)
{
    m_tocken.reset(new int(0));

    wxBoxSizer *m_main_sizer = get_main_sizer(score_data->local_to_url_image, score_data->comment_text);

    m_image_url_paths = score_data->image_url_paths;

    this->SetSizer(m_main_sizer);
    Fit();
    Layout();
    wxGetApp().UpdateDlgDarkUI(this);
}

ScoreDialog::~ScoreDialog() {}

void ScoreDialog::on_dpi_changed(const wxRect &suggested_rect) {}

void ScoreDialog::OnBitmapClicked(wxMouseEvent &event)
{
    wxStaticBitmap *clickedBitmap = dynamic_cast<wxStaticBitmap *>(event.GetEventObject());
    if (m_image.find(clickedBitmap) != m_image.end()) {
        if (!m_image[clickedBitmap].is_selected) {
            for (auto panel : m_image[clickedBitmap].image_broad) { panel->Show(); }
            m_image[clickedBitmap].is_selected = true;
            m_selected_image_list.insert(clickedBitmap);
        } else {
            for (auto panel : m_image[clickedBitmap].image_broad) { panel->Hide(); }
            m_image[clickedBitmap].is_selected = false;
            m_selected_image_list.erase(clickedBitmap);
            m_selected_image_list.erase(clickedBitmap);
        }
    }
    if (m_selected_image_list.empty())
        m_delete_photo->Hide();
    else
        m_delete_photo->Show();
    Fit();
    Layout();
}

std::set<std::pair<wxStaticBitmap *, wxString>> ScoreDialog::add_need_upload_imgs()
{
    std::set<std::pair<wxStaticBitmap *, wxString>> need_upload_images;
    for (auto bitmap : m_image) {
        if (!bitmap.second.is_uploaded) {
            wxString &local_image_path = bitmap.second.local_image_url;
            if (!local_image_path.empty()) { need_upload_images.insert(std::make_pair(bitmap.first, local_image_path)); }
        }
    }
    return need_upload_images;
}

std::pair<wxStaticBitmap *, ScoreDialog::ImageMsg> ScoreDialog::create_local_thumbnail(wxString &local_path)
{
    std::pair<wxStaticBitmap *, ImageMsg> bitmap_to_image_msg;
    if (local_path.empty()) return bitmap_to_image_msg;

    ImageMsg cur_image_msg;
    cur_image_msg.local_image_url = local_path;
    cur_image_msg.img_url_paths   = "";
    cur_image_msg.is_uploaded     = false;

    wxStaticBitmap *imageCtrl = new wxStaticBitmap(this, wxID_ANY, wxBitmap(wxImage(local_path, wxBITMAP_TYPE_ANY).Rescale(FromDIP(80), FromDIP(60))), wxDefaultPosition,
                                                   wxDefaultSize, 0);
    imageCtrl->Bind(wxEVT_LEFT_DOWN, &ScoreDialog::OnBitmapClicked, this);

    m_image_sizer->Add(create_broad_sizer(imageCtrl, cur_image_msg), 0, wxALL, 5);

    bitmap_to_image_msg.first  = imageCtrl;
    bitmap_to_image_msg.second = cur_image_msg;
    BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << ": local picture is download";
    return bitmap_to_image_msg;
}

std::pair<wxStaticBitmap *, ScoreDialog::ImageMsg> ScoreDialog::create_oss_thumbnail(std::string &oss_path)
{
    std::pair<wxStaticBitmap *, ImageMsg> bitmap_to_image_msg;
    if (oss_path.empty()) return bitmap_to_image_msg;

    ImageMsg cur_image_msg;
    cur_image_msg.local_image_url = "";
    cur_image_msg.img_url_paths   = oss_path;
    cur_image_msg.is_uploaded     = true;

    wxImage         image(Slic3r::resources_dir() + "/images/oss_picture_loading.png", wxBITMAP_TYPE_ANY);
    wxStaticBitmap *imageCtrl = new wxStaticBitmap(this, wxID_ANY, wxBitmap(image.Rescale(FromDIP(80), FromDIP(60))), wxDefaultPosition, wxDefaultSize, 0);
    imageCtrl->Bind(wxEVT_LEFT_DOWN, &ScoreDialog::OnBitmapClicked, this);

    Slic3r::Http http   = Slic3r::Http::get(oss_path);
    std::string  suffix = oss_path.substr(oss_path.find_last_of(".") + 1);
    http.header("accept", "image/" + suffix) //"image/" + suffix
        .header("Accept-Encoding", "gzip")
        .on_complete([this, imageCtrl, time = std::weak_ptr<int>(m_tocken)](std::string body, unsigned int status) {
            if (time.expired()) return;
            wxMemoryInputStream stream(body.data(), body.size());
            wxImage             success_image;
            if (success_image.LoadFile(stream, wxBITMAP_TYPE_ANY)) {
                CallAfter([this, success_image, imageCtrl]() { update_static_bitmap(imageCtrl, success_image); });

            } else {
                CallAfter([this, imageCtrl]() { update_static_bitmap(imageCtrl, fail_image); });
            }
        })
        .on_error([this, imageCtrl, &oss_path](std::string body, std::string error, unsigned status) {
            BOOST_LOG_TRIVIAL(info) << "load oss picture failed, oss path: " << oss_path << " status:" << status << " error:" << error;
            CallAfter([this, imageCtrl]() { update_static_bitmap(imageCtrl, fail_image); });
        })
        .perform();

    m_image_sizer->Add(create_broad_sizer(imageCtrl, cur_image_msg), 0, wxALL, 5);

    bitmap_to_image_msg.first  = imageCtrl;
    bitmap_to_image_msg.second = cur_image_msg;
    BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << ": oss picture is download";
    return bitmap_to_image_msg;
}

void ScoreDialog::update_static_bitmap(wxStaticBitmap *static_bitmap, wxImage image)
{
    static_bitmap->SetBitmap(wxBitmap(image.Rescale(FromDIP(80), FromDIP(60))));
    Layout();
    Fit();
    // Refresh();
}

wxBoxSizer *ScoreDialog::create_broad_sizer(wxStaticBitmap *bitmap, ImageMsg &cur_image_msg)
{
    // tb: top and bottom  lr: left and right
    auto m_image_tb_broad = new wxBoxSizer(wxVERTICAL);
    auto line_top         = new wxPanel(this, wxID_ANY, wxDefaultPosition, wxSize(-1, 1), wxTAB_TRAVERSAL);
    line_top->SetBackgroundColour(wxColour(0xA6, 0xa9, 0xAA));
    m_image_tb_broad->Add(line_top, 0, wxEXPAND, 0);
    cur_image_msg.image_broad.push_back(line_top);
    line_top->Hide();

    auto m_image_lr_broad = new wxBoxSizer(wxHORIZONTAL);
    auto line_left        = new wxPanel(this, wxID_ANY, wxDefaultPosition, wxSize(1, -1), wxTAB_TRAVERSAL);
    line_left->SetBackgroundColour(wxColour(0xA6, 0xa9, 0xAA));
    m_image_lr_broad->Add(line_left, 0, wxEXPAND, 0);
    cur_image_msg.image_broad.push_back(line_left);
    line_left->Hide();

    m_image_lr_broad->Add(bitmap, 0, wxALL, 5);

    auto line_right = new wxPanel(this, wxID_ANY, wxDefaultPosition, wxSize(1, -1), wxTAB_TRAVERSAL);
    line_right->SetBackgroundColour(wxColour(0xA6, 0xa9, 0xAA));
    m_image_lr_broad->Add(line_right, 0, wxEXPAND, 0);
    m_image_tb_broad->Add(m_image_lr_broad, 0, wxEXPAND, 0);
    cur_image_msg.image_broad.push_back(line_right);
    line_right->Hide();

    auto line_bottom = new wxPanel(this, wxID_ANY, wxDefaultPosition, wxSize(-1, 1), wxTAB_TRAVERSAL);
    line_bottom->SetBackgroundColour(wxColour(0xA6, 0xa9, 0xAA));
    m_image_tb_broad->Add(line_bottom, 0, wxEXPAND, 0);
    cur_image_msg.image_broad.push_back(line_bottom);
    line_bottom->Hide();

    cur_image_msg.is_selected    = false;
    cur_image_msg.image_tb_broad = m_image_tb_broad;

    return m_image_tb_broad;
}

void ScoreDialog::init()
{
    SetBackgroundColour(*wxWHITE);
    SetMinSize(wxSize(FromDIP(540), FromDIP(380)));

    fail_image = wxImage(Slic3r::resources_dir() + "/images/oss_picture_load_failed.png", wxBITMAP_TYPE_ANY);
    // icon
    std::string icon_path = (boost::format("%1%/images/QIDIStudio.ico") % resources_dir()).str();
    SetIcon(wxIcon(encode_path(icon_path.c_str()), wxBITMAP_TYPE_ICO));
}

wxBoxSizer *ScoreDialog::get_score_sizer()
{
    wxBoxSizer   *score_sizer       = new wxBoxSizer(wxHORIZONTAL);
    wxStaticText *static_score_text = new wxStaticText(this, wxID_ANY, _L("Rate"), wxDefaultPosition, wxDefaultSize, 0);
    static_score_text->Wrap(-1);
    score_sizer->Add(static_score_text, 1, wxEXPAND | wxLEFT, FromDIP(24));
    score_sizer->Add(0, 0, 1, wxEXPAND, 0);
    return score_sizer;
}

wxBoxSizer *ScoreDialog::get_star_sizer()
{
    wxBoxSizer *static_score_star_sizer = new wxBoxSizer(wxHORIZONTAL);
    static_score_star_sizer->AddSpacer(FromDIP(20));
    m_score_star.resize(5);
    for (int i = 0; i < m_score_star.size(); ++i) {
        if (!m_success_printed && m_star_count > 3) {
            m_star_count = 3;
            warning_text->Show();
            Layout();
            Fit();
        }
        if (i < m_star_count) {
            m_score_star[i] = new ScalableButton(this, wxID_ANY, "score_star_light", wxEmptyString, wxSize(FromDIP(26), FromDIP(26)), wxDefaultPosition,
                                                 wxBU_EXACTFIT | wxNO_BORDER, true, 26);
        } else
            m_score_star[i] = new ScalableButton(this, wxID_ANY, "score_star_dark", wxEmptyString, wxSize(FromDIP(26), FromDIP(26)), wxDefaultPosition,
                                                 wxBU_EXACTFIT | wxNO_BORDER, true, 26);

        m_score_star[i]->SetMinSize(wxSize(FromDIP(26), FromDIP(26)));
        m_score_star[i]->SetMaxSize(wxSize(FromDIP(26), FromDIP(26)));
        m_score_star[i]->Bind(wxEVT_LEFT_DOWN, [this, i](auto &e) {
            if (!m_success_printed && i >= 3) {
                warning_text->Show();
                Layout();
                Fit();
                return;
            } else { 
                warning_text->Hide();
                Layout();
                Fit();
            }
            for (int j = 0; j < m_score_star.size(); ++j) {
                ScalableBitmap light_star = ScalableBitmap(nullptr, "score_star_light", 26);
                m_score_star[j]->SetBitmap(light_star.bmp());
                if (m_score_star[j] == m_score_star[i]) {
                    m_star_count = j + 1;
                    break;
                }
            }
            for (int k = m_star_count; k < m_score_star.size(); ++k) {
                ScalableBitmap dark_star = ScalableBitmap(nullptr, "score_star_dark", 26);
                m_score_star[k]->SetBitmap(dark_star.bmp());
            }
        });
        static_score_star_sizer->Add(m_score_star[i], 1, wxEXPAND | wxLEFT, FromDIP(5));
    }

    return static_score_star_sizer;
}

wxBoxSizer *ScoreDialog::get_comment_text_sizer()
{
    wxBoxSizer   *m_comment_sizer     = new wxBoxSizer(wxHORIZONTAL);
    wxStaticText *static_comment_text = new wxStaticText(this, wxID_ANY, _L("Comment"), wxDefaultPosition, wxDefaultSize, 0);
    static_comment_text->Wrap(-1);
    m_comment_sizer->Add(static_comment_text, 1, wxEXPAND | wxLEFT, FromDIP(24));
    m_comment_sizer->Add(0, 0, 1, wxEXPAND, 0);
    return m_comment_sizer;
}

void ScoreDialog::create_comment_text(const wxString &comment)
{
    m_comment_text = new wxTextCtrl(this, wxID_ANY, "", wxDefaultPosition, wxSize(FromDIP(492), FromDIP(104)), wxTE_MULTILINE);
    m_comment_text->SetBackgroundColour(wxColor(*wxWHITE));

    if (!comment.empty()) { m_comment_text->SetValue(comment); }
    m_comment_text->SetHint(_L("Rate this print"));
    m_comment_text->SetBackgroundColour(*wxWHITE);
    // m_comment_text->SetForegroundColour(wxColor("#BBBBBB"));
    m_comment_text->SetMinSize(wxSize(FromDIP(492), FromDIP(104)));

    m_comment_text->Bind(wxEVT_SET_FOCUS, [this](auto &event) {
        if (wxGetApp().dark_mode()) {
            m_comment_text->SetForegroundColour(wxColor(*wxWHITE));
        } else
            m_comment_text->SetForegroundColour(wxColor(*wxBLACK));
        m_comment_text->Refresh();
        event.Skip();
    });
}

wxBoxSizer *ScoreDialog::get_photo_btn_sizer()
{
    wxBoxSizer     *m_photo_sizer    = new wxBoxSizer(wxHORIZONTAL);
    ScalableBitmap  little_photo     = wxGetApp().dark_mode() ? ScalableBitmap(this, "single_little_photo_dark", 20) : ScalableBitmap(this, "single_little_photo", 20);
    wxStaticBitmap *little_photo_img = new wxStaticBitmap(this, wxID_ANY, little_photo.bmp(), wxDefaultPosition, wxSize(FromDIP(20), FromDIP(20)), 0);
    m_photo_sizer->Add(little_photo_img, 0, wxEXPAND | wxLEFT, FromDIP(24));
    m_add_photo = new Label(this, _L("Add Photo"));
    m_add_photo->SetBackgroundColour(*wxWHITE);
    // m_add_photo->SetForegroundColour(wxColor("#898989"));
    m_add_photo->SetSize(wxSize(-1, FromDIP(20)));
    m_photo_sizer->Add(m_add_photo, 0, wxEXPAND | wxLEFT, FromDIP(12));

    m_delete_photo = new Label(this, _L("Delete Photo"));
    m_delete_photo->SetBackgroundColour(*wxWHITE);
    // m_delete_photo->SetForegroundColour(wxColor("#898989"));
    m_delete_photo->SetSize(wxSize(-1, FromDIP(20)));
    m_photo_sizer->Add(m_delete_photo, 0, wxEXPAND | wxLEFT, FromDIP(12));
    m_delete_photo->Hide();
    m_photo_sizer->Add(0, 0, 1, wxEXPAND, 0);

    m_add_photo->Bind(wxEVT_LEFT_DOWN, [this](auto &e) {
        // add photo logic
        wxFileDialog openFileDialog(this, "Select Images", "", "", "Image files (*.png;*.jpg;*jpeg)|*.png;*.jpg;*.jpeg", wxFD_OPEN | wxFD_FILE_MUST_EXIST | wxFD_MULTIPLE);

        if (openFileDialog.ShowModal() == wxID_CANCEL) return;

        wxArrayString filePaths;
        openFileDialog.GetPaths(filePaths);
        // wxArrayString filePaths_reduction;
        std::vector<std::pair<wxString, std::string>> local_path;
        for (int i = 0; i < filePaths.GetCount(); i++) { // It's ugly, but useful
            bool is_repeat = false;
            for (auto image : m_image) {
                if (filePaths[i] == image.second.local_image_url) {
                    is_repeat = true;
                    continue;
                }
            }
            if (!is_repeat) {
                local_path.push_back(std::make_pair(filePaths[i], ""));
                if (local_path.size() + m_image.size() > m_photo_nums) { break; }
            }
        }

        load_photo(local_path);

        m_image_sizer->Layout();
        this->Fit();
        this->Layout();
    });

    m_delete_photo->Bind(wxEVT_LEFT_DOWN, [this](auto &e) {
        for (auto it = m_selected_image_list.begin(); it != m_selected_image_list.end();) {
            auto bitmap = *it;
            m_image_sizer->Detach(m_image[bitmap].image_tb_broad);
            m_image[bitmap].image_tb_broad->DeleteWindows();

            m_image.erase(bitmap);
            it = m_selected_image_list.erase(it);
        }
        m_image_url_paths.clear();
        for (const std::pair<wxStaticBitmap *, ImageMsg> &bitmap : m_image) {
            if (bitmap.second.is_uploaded) {
                if (!bitmap.second.img_url_paths.empty()) { m_image_url_paths.push_back(bitmap.second.img_url_paths); }
            }
        }
        m_delete_photo->Hide();
        Layout();
        Fit();
    });

    return m_photo_sizer;
}

wxBoxSizer *ScoreDialog::get_button_sizer()
{
    wxBoxSizer *bSizer_button = new wxBoxSizer(wxHORIZONTAL);
    bSizer_button->Add(0, 0, 1, wxEXPAND, 0);

    StateColor btn_bg_blue(std::pair<wxColour, int>(wxColour(95, 82, 253), StateColor::Pressed), std::pair<wxColour, int>(wxColour(129, 150, 255), StateColor::Hovered),
                            std::pair<wxColour, int>(AMS_CONTROL_BRAND_COLOUR, StateColor::Normal));

    m_button_ok = new Button(this, _L("Submit"));
    m_button_ok->SetBackgroundColor(btn_bg_blue);
    m_button_ok->SetBorderColor(*wxWHITE);
    m_button_ok->SetTextColor(wxColour("#FFFFFE"));
    m_button_ok->SetFont(Label::Body_12);
    m_button_ok->SetSize(wxSize(FromDIP(58), FromDIP(24)));
    m_button_ok->SetMinSize(wxSize(FromDIP(58), FromDIP(24)));
    m_button_ok->SetCornerRadius(FromDIP(12));
    bSizer_button->Add(m_button_ok, 0, wxRIGHT, FromDIP(24));

    m_button_ok->Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent &e) {
        m_upload_status_code = StatusCode::UPLOAD_PROGRESS;

        if (m_star_count == 0) {
            MessageDialog dlg(this, _L("Please click on the star first."), wxString(SLIC3R_APP_FULL_NAME) + " - " + _L("InFo"), wxOK);
            dlg.ShowModal();
            return;
        }

        std::set<std::pair<wxStaticBitmap *, wxString>> need_upload_images = add_need_upload_imgs();
        BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << ": get need upload picture count: " << need_upload_images.size();

        std::string  comment = into_u8(m_comment_text->GetValue());
        unsigned int http_code;
        std::string  http_error;
        wxString     error_info;

        if (!need_upload_images.empty()) {
            std::string config;
            int         ret = wxGetApp().getAgent()->get_oss_config(config, wxGetApp().app_config->get_country_code(), http_code, http_error);
            if (ret == -1) {
                error_info += into_u8(_L("Get oss config failed.")) + "\n\thttp code: " + std::to_string(http_code) + "\n\thttp error: " + http_error;
                BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << ": get oss config filed and http_error: " << http_error;
                m_upload_status_code = StatusCode::UPLOAD_EXIST_ISSUE;
            }
            if (m_upload_status_code == StatusCode::UPLOAD_PROGRESS) {
                int             need_upload_nums   = need_upload_images.size();
                int             upload_nums        = 0;
                int             upload_failed_nums = 0;
                ProgressDialog *progress_dialog    = new ProgressDialog(_L("Upload Pictures"),
                                                                        _L("Number of images successfully uploaded") + ": " + std::to_string(upload_nums) + "/" +
                                                                            std::to_string(need_upload_nums),
                                                                        need_upload_nums, this);
                for (std::set<std::pair<wxStaticBitmap *, wxString>>::iterator it = need_upload_images.begin(); it != need_upload_images.end();) {
                    std::pair<wxStaticBitmap *, wxString> need_upload     = *it;
                    std::string                           need_upload_uf8 = into_u8(need_upload.second);
                    // Local path when incoming, cloud path when outgoing
                    ret = wxGetApp().getAgent()->put_rating_picture_oss(config, need_upload_uf8, m_model_id, m_profile_id, http_code, http_error);
                    std::unordered_map<wxStaticBitmap *, ImageMsg>::iterator iter;
                    switch (ret) {
                    case 0:
                        upload_nums++;
                        iter = m_image.find(need_upload.first);
                        if (m_image.end() != iter) {
                            iter->second.img_url_paths = need_upload_uf8;
                            iter->second.is_uploaded   = true;
                            m_image_url_paths.push_back(need_upload_uf8);
                        }
                        it++;
                        progress_dialog->Update(upload_nums,
                                                _L("Number of images successfully uploaded") + ": " + std::to_string(upload_nums) + "/" + std::to_string(need_upload_nums));
                        progress_dialog->Fit();
                        BOOST_LOG_TRIVIAL(info) << "put_rating_picture_oss: model_id [" << m_model_id << "] profile_id [" << m_profile_id << "] http_code [" << http_code
                                                << "] http_error [" << http_error << "] config [" << config << "]  image_path [" << need_upload.second << "]";
                        break;
                    case -1:
                        error_info += need_upload.second + _L(" upload failed").ToUTF8().data() + "\n\thttp code:" + std::to_string(http_code) + "\n\thttp_error:" + http_error +
                                      "\n";
                        m_upload_status_code = StatusCode::UPLOAD_IMG_FAILED;
                        ++it;
                        break;
                    case QIDI_NETWORK_ERR_PARSE_CONFIG_FAILED:
                        error_info += need_upload.second + _L(" upload config parse failed\n").ToUTF8().data() + "\n";
                        m_upload_status_code = StatusCode::UPLOAD_IMG_FAILED;
                        ++it;
                        break;
                    case QIDI_NETWORK_ERR_NO_CORRESPONDING_BUCKET:
                        error_info += need_upload.second + _L(" No corresponding storage bucket\n").ToUTF8().data() + "\n";
                        m_upload_status_code = StatusCode::UPLOAD_IMG_FAILED;
                        ++it;
                        break;
                    case QIDI_NETWORK_ERR_OPEN_FILE_FAILED:
                        error_info += need_upload.second + _L(" can not be opened\n").ToUTF8().data() + "\n";
                        m_upload_status_code = StatusCode::UPLOAD_IMG_FAILED;
                        ++it;
                        break;
                    }
                }
                progress_dialog->Hide();
                if (progress_dialog) {
                    delete progress_dialog;
                    progress_dialog = nullptr;
                }

                if (m_upload_status_code == StatusCode::UPLOAD_IMG_FAILED) {
                    std::string   upload_failed_images = into_u8(_L("The following issues occurred during the process of uploading images. Do you want to ignore them?\n\n"));
                    MessageDialog dlg_info(this, upload_failed_images + error_info, wxString(_L("info")), wxOK | wxNO | wxCENTER);
                    if (dlg_info.ShowModal() == wxID_OK) { m_upload_status_code = StatusCode::UPLOAD_PROGRESS; }
                }
            }
        }

        if (m_upload_status_code == StatusCode::UPLOAD_PROGRESS) {
            int            ret = wxGetApp().getAgent()->put_model_mall_rating(m_rating_id, m_star_count, comment, m_image_url_paths, http_code, http_error);
            MessageDialog *dlg_info;
            switch (ret) {
            case 0: EndModal(wxID_OK); break;
            case QIDI_NETWORK_ERR_GET_RATING_ID_FAILED:
                dlg_info = new MessageDialog(this, _L("Synchronizing the printing results. Please retry a few seconds later."), wxString(_L("info")), wxOK | wxCENTER);
                dlg_info->ShowModal();
                delete dlg_info;
                break;
            default: // Upload failed and obtaining instance_id failed
                if (ret == -1)
                    error_info += _L("Upload failed\n").ToUTF8().data();
                else
                    error_info += _L("obtaining instance_id failed\n").ToUTF8().data();
                if (!error_info.empty()) { BOOST_LOG_TRIVIAL(info) << error_info; }

                dlg_info = new MessageDialog(this,
                                             _L("Your comment result cannot be uploaded due to some reasons. As follows:\n\n  error code: ") + std::to_string(http_code) +
                                                 "\n  " + _L("error message: ") + http_error + _L("\n\nWould you like to redirect to the webpage for rating?"),
                                             wxString(_L("info")), wxOK | wxNO | wxCENTER);
                BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << ": upload rating picture failed and http error" << http_error;
                if (dlg_info->ShowModal() == wxID_OK) {
                    market_model_scoring_page(m_design_id);
                    EndModal(wxID_OK);
                }
                delete dlg_info;
                break;
            }
        } else if (m_upload_status_code == StatusCode::UPLOAD_IMG_FAILED) {
            MessageDialog *dlg_info = new MessageDialog(this, _L("Some of your images failed to upload. Would you like to redirect to the webpage for rating?"),
                                                        wxString(_L("info")), wxOK | wxNO | wxCENTER);
            BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << ": upload rating picture failed or get oss config failed";
            if (dlg_info->ShowModal() == wxID_OK) {
                market_model_scoring_page(m_design_id);
                EndModal(wxID_OK);
            }
            delete dlg_info;
            if (!error_info.empty()) { BOOST_LOG_TRIVIAL(info) << error_info; }
        }
    });

    StateColor btn_bg_white(std::pair<wxColour, int>(wxColour(206, 206, 206), StateColor::Pressed), std::pair<wxColour, int>(wxColour(238, 238, 238), StateColor::Hovered),
                            std::pair<wxColour, int>(*wxWHITE, StateColor::Normal));

    m_button_cancel = new Button(this, _L("Cancel"));
    m_button_cancel->SetBackgroundColor(btn_bg_white);
    m_button_cancel->SetBorderColor(wxColour(38, 46, 48));
    m_button_cancel->SetFont(Label::Body_12);
    m_button_cancel->SetSize(wxSize(FromDIP(58), FromDIP(24)));
    m_button_cancel->SetMinSize(wxSize(FromDIP(58), FromDIP(24)));
    m_button_cancel->SetCornerRadius(FromDIP(12));
    bSizer_button->Add(m_button_cancel, 0, wxRIGHT, FromDIP(24));

    m_button_cancel->Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent &e) { EndModal(wxID_CANCEL); });

    return bSizer_button;
}

void ScoreDialog::load_photo(const std::vector<std::pair<wxString, std::string>> &filePaths)
{
    for (size_t i = 0; i < filePaths.size(); ++i) {
        if (m_image.size() < m_photo_nums) {
            std::pair<wxString, std::string> local_to_url_path = filePaths[i];
            wxString                         filePath          = local_to_url_path.first;

            ImageMsg cur_image_msg;

            if (filePath.empty()) { // local img path is empty, oss url path is exist
                std::string oss_url_path = local_to_url_path.second;
                // to do: load oss image, create wxStaticBitmap

                if (!oss_url_path.empty()) { m_image.insert(create_oss_thumbnail(oss_url_path)); }
                continue;
            } else {
                m_image.insert(create_local_thumbnail(filePath));
            }

        } else {
            MessageDialog *dlg_info_up_to_8 = new MessageDialog(this, _L("You can select up to 16 images."), wxString(_L("info")), wxOK | wxCENTER);
            dlg_info_up_to_8->ShowModal();
            break;
        }
    }
}

wxBoxSizer *ScoreDialog::get_main_sizer(const std::vector<std::pair<wxString, std::string>> &images, const wxString &comment)
{
    init();
    wxBoxSizer *m_main_sizer = new wxBoxSizer(wxVERTICAL);
    // top line
    auto m_line_top = new wxPanel(this, wxID_ANY, wxDefaultPosition, wxSize(-1, 1), wxTAB_TRAVERSAL);
    m_line_top->SetBackgroundColour(wxColour(0xA6, 0xa9, 0xAA));
    m_main_sizer->Add(m_line_top, 0, wxEXPAND, 0);
    m_main_sizer->Add(0, 0, 0, wxTOP, FromDIP(32));

    warning_text = new wxStaticText(this, wxID_ANY, _L("At least one successful print record of this print profile is required \nto give a positive rating(4 or 5stars)."));
    warning_text->SetForegroundColour(*wxRED);
    warning_text->SetFont(::Label::Body_13);

    wxBoxSizer *score_sizer = get_score_sizer();
    m_main_sizer->Add(score_sizer, 0, wxEXPAND, FromDIP(20));
    m_main_sizer->Add(0, 0, 0, wxBOTTOM, FromDIP(8));

    wxBoxSizer *static_score_star_sizer = get_star_sizer();
    m_main_sizer->Add(static_score_star_sizer, 1, wxEXPAND | wxBOTTOM, FromDIP(20));

    m_main_sizer->Add(warning_text, 0, wxEXPAND | wxLEFT, FromDIP(24));
    m_main_sizer->Add(0, 0, 0, wxBOTTOM, FromDIP(8));
    warning_text->Hide();

    wxBoxSizer *m_comment_sizer = get_comment_text_sizer();
    m_main_sizer->Add(m_comment_sizer, 0, wxEXPAND, FromDIP(20));
    m_main_sizer->Add(0, 0, 0, wxBOTTOM, FromDIP(8));

    create_comment_text(comment);
    m_main_sizer->Add(m_comment_text, 0, wxLEFT, FromDIP(24));

    wxBoxSizer *m_photo_sizer = get_photo_btn_sizer();
    m_main_sizer->Add(m_photo_sizer, 0, wxEXPAND | wxTOP, FromDIP(8));

    m_image_sizer = new wxGridSizer(5, FromDIP(5), FromDIP(5));
    if (!images.empty()) { load_photo(images); }
    m_main_sizer->Add(m_image_sizer, 0, wxEXPAND | wxLEFT, FromDIP(24));
    m_main_sizer->Add(0, 0, 1, wxEXPAND, 0);

    wxBoxSizer *bSizer_button = get_button_sizer();
    m_main_sizer->Add(bSizer_button, 0, wxEXPAND | wxBOTTOM, FromDIP(24));

    return m_main_sizer;
}

ScoreData ScoreDialog::get_score_data()
{
    ScoreData score_data;
    score_data.rating_id       = m_rating_id;
    score_data.design_id       = m_design_id;
    score_data.model_id        = m_model_id;
    score_data.profile_id      = m_profile_id;
    score_data.star_count      = m_star_count;
    score_data.success_printed = m_success_printed;
    score_data.comment_text    = m_comment_text->GetValue();
    score_data.image_url_paths = m_image_url_paths;
    for (auto img : m_image) { score_data.local_to_url_image.push_back(std::make_pair(img.second.local_image_url, img.second.img_url_paths)); }

    return score_data;
}

void ScoreDialog::set_comment(std::string comment)
{
    if (m_comment_text) { m_comment_text->SetValue(wxString::FromUTF8(comment)); }
}

void ScoreDialog::set_cloud_bitmap(std::vector<std::string> cloud_bitmaps)
{
    m_image_url_paths = cloud_bitmaps;
    for (std::string &url : cloud_bitmaps) {
        if (std::string::npos == url.find(m_model_id)) continue;
        m_image.insert(create_oss_thumbnail(url));
    }
    Layout();
    Fit();
}

RectTextPanel::RectTextPanel(wxWindow *parent) : wxPanel(parent)
{
    SetFont(::Label::Body_12);
    Bind(wxEVT_PAINT, &RectTextPanel::OnPaint, this);
}

void RectTextPanel::setText(const wxString text)
{
    if (this->text != text) {
        this->text = text;
        Rescale();
    }
}

void RectTextPanel::Rescale()
{
    wxSize contentSize = GetTextExtent(text);
    contentSize.y += FromDIP(4);
    contentSize.x += FromDIP(4);
    SetMaxSize(contentSize);
    SetMinSize(contentSize);
    SetSize(contentSize);
    Refresh();
}

void RectTextPanel::OnPaint(wxPaintEvent &event)
{
    const auto &size = GetSize();

    wxPaintDC dc(this);

    dc.SetBrush(wxBrush(wxColour("#4479fb")));
    dc.SetPen(wxPen(wxColour("#4479fb")));
    dc.DrawRoundedRectangle(size, FromDIP(4));
    dc.SetTextForeground(wxColour(255, 255, 255));
    dc.DrawText(text, wxPoint(FromDIP(2), FromDIP(2)));
}

//cj_5
void StatusBasePanel::update_hms_data(const std::vector<QDSDeviceErrorData>& items, const std::string& device_id)
{
    // Device changed — reset state
    if (m_hms_device_id != device_id) {
        m_hms_device_id = device_id;
        m_hms_items.clear();
        m_hms_has_unread = false;
    }

    // New errors appeared — mark as unread
    if (items.size() > m_hms_items.size())
        m_hms_has_unread = true;

    m_hms_items = items;

    if (m_hms_btn)
        m_hms_btn->set_has_errors(m_hms_has_unread && !m_hms_items.empty());

    //cj_5 Notify open HMS dialog to refresh when new data arrives
    if (m_hms_dlg)
        m_hms_dlg->notify_new_data();

    
}

void StatusBasePanel::clear_hms_unread()
{
    m_hms_has_unread = false;
    if (m_hms_btn)
        m_hms_btn->set_has_errors(false);
}

//y84
void StatusBasePanel::update_setting_options(){
    if(m_setting_dlg)
        m_setting_dlg->update_spaghetti_detection_from_device();
}

}} // namespace Slic3r::GUI
