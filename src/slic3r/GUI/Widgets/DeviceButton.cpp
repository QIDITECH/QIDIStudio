#include "DeviceButton.hpp"

#include <wx/dcgraph.h>
#include <wx/dc.h>
#include <wx/dcclient.h>

BEGIN_EVENT_TABLE(DeviceButton, StaticBox)

EVT_LEFT_DOWN(DeviceButton::mouseDown)
EVT_LEFT_UP(DeviceButton::mouseReleased)
EVT_MOUSE_CAPTURE_LOST(DeviceButton::mouseCaptureLost)
EVT_KEY_DOWN(DeviceButton::keyDownUp)
EVT_KEY_UP(DeviceButton::keyDownUp)

// catch paint events
EVT_PAINT(DeviceButton::paintEvent)

END_EVENT_TABLE()

/*
 * Called by the system of by wxWidgets when the panel needs
 * to be redrawn. You can also trigger this call by
 * calling Refresh()/Update().
 */

//y40
DeviceButton::DeviceButton(wxString name_text, wxString ip_text, wxString apikey_text) : paddingSize(10, 8), m_name_text(name_text), m_ip_text(ip_text), m_apikey(apikey_text)
{
    background_color = StateColor(
        std::make_pair(0xF5F5F5, (int) StateColor::Disabled),
        std::make_pair(0xE6F7FF, (int) StateColor::Hovered | StateColor::Checked),
        std::make_pair(0x4479fb, (int) StateColor::Checked),
        std::make_pair(0xF0F0F0, (int) StateColor::Hovered), 
        std::make_pair(0xFFFFFF, (int) StateColor::Normal));
    text_color       = StateColor(
        std::make_pair(0xCCCCCC, (int) StateColor::Disabled), 
        std::make_pair(0x666666, (int) StateColor::Checked),
        std::make_pair(0x666666, (int) StateColor::Normal));
}

//y40
DeviceButton::DeviceButton(wxWindow *parent,
                             wxString  text,
                             wxString  icon,
                             long      style,
                             wxSize    iconSize /* = wxSize(16, 16)*/,
                             wxString  name_text,
                             wxString  ip_text,
                             wxString  apikey_text)
    : DeviceButton(name_text,ip_text, apikey_text)
{
    //y76
    style = wxBORDER_NONE;
    paddingSize = wxSize(8, 5);
    Create(parent, text, icon, style, iconSize);
}


DeviceButton::DeviceButton(wxWindow* parent,
    wxString  icon,
    long      style)
{
    // y20
    style = wxBORDER_NONE;
    paddingSize = wxSize(8, 5);
    wxSize iconSize = wxSize(20, 20);
    Create(parent, "", icon, style, iconSize);
}

bool DeviceButton::Create(wxWindow *parent, wxString text, wxString icon, long style, wxSize iconSize /* = wxSize(16, 16)*/)
{
    StaticBox::Create(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, style);
    state_handler.attach({&text_color});
    state_handler.update_binds();
    wxWindow::SetFont(wxFont(15, wxFONTFAMILY_SWISS, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL, false, "Microsoft YaHei"));

    wxString    device_nameText = text;
    wxWindow::SetLabel(device_nameText);

    if (!icon.IsEmpty()) {
        this->active_icon = ScalableBitmap(this, icon.ToStdString(), iconSize.x);
    }
    messureSize();
    return true;
}

void DeviceButton::SetLabel(const wxString &label)
{
    wxWindow::SetLabel(label);
    messureSize();
    Refresh();
}

void DeviceButton::SetIconWithSize(const wxString &icon, wxSize iconSize)
{
    if (!icon.IsEmpty()) {
        this->active_icon = ScalableBitmap(this, icon.ToStdString(), iconSize.x);
    } else {
        this->active_icon = ScalableBitmap();
    }
    messureSize();
    Refresh();
}

void DeviceButton::SetIcon(const wxString &icon)
{
    if (!icon.IsEmpty()) {
        this->active_icon = ScalableBitmap(this, icon.ToStdString(), this->active_icon.px_cnt());
    }
    else
    {
        this->active_icon = ScalableBitmap();
    }
    Refresh();
}

void DeviceButton::SetInactiveIcon(const wxString &icon)
{
    if (!icon.IsEmpty()) {
        this->inactive_icon = ScalableBitmap(this, icon.ToStdString(), this->active_icon.px_cnt());
    } else {
        this->inactive_icon = ScalableBitmap();
    }
    Refresh();
}

void DeviceButton::SetMinSize(const wxSize &size)
{
    minSize = size;
    messureSize();
}

void DeviceButton::SetPaddingSize(const wxSize &size)
{
    paddingSize = size;
    messureSize();
}

void DeviceButton::SetTextColor(StateColor const &color)
{
    text_color = color;
    state_handler.update_binds();
    Refresh();
}

void DeviceButton::SetTextColorNormal(wxColor const &color)
{
    text_color.setColorForStates(color, 0);
    Refresh();
}

bool DeviceButton::Enable(bool enable)
{
    bool result = wxWindow::Enable(enable);
    if (result) {
        wxCommandEvent e(EVT_ENABLE_CHANGED);
        e.SetEventObject(this);
        GetEventHandler()->ProcessEvent(e);
    }
    return result;
}

void DeviceButton::SetCanFocus(bool canFocus) { this->canFocus = canFocus; }

void DeviceButton::SetIsSimpleMode(bool isSimpleMode)
{
    m_isSimpleMode = isSimpleMode;
    if ((this->active_icon.bmp().IsOk())) {
        if (m_isSimpleMode) {
            SetIconWithSize(this->active_icon.name(), wxSize(25, 25));
        } else {
            SetIconWithSize(this->active_icon.name(), wxSize(80, 80));
        }
    } else {
        messureSize();
        Refresh();
    }
}

void DeviceButton::SetIsSelected(bool isSelected)
{
    m_isSelected = isSelected;
    if (m_isSelected) {
        StateColor selected_bg(std::pair<wxColour, int>(wxColour(230, 237, 255), StateColor::Pressed),
                               std::pair<wxColour, int>(wxColour(230, 237, 255), StateColor::Hovered),
                               std::pair<wxColour, int>(wxColour(230, 237, 255), StateColor::Normal));
        SetBackgroundColor(selected_bg);

        text_color.setColorForStates(wxColour(102, 102, 102), (int)StateColor::Checked);
    } else {
        StateColor normal_bg(std::pair<wxColour, int>(wxColour(230, 237, 255), StateColor::Pressed),
                             std::pair<wxColour, int>(wxColour(230, 247, 255), StateColor::Hovered),
                             std::pair<wxColour, int>(wxColour(255, 255, 255), StateColor::Normal));
        SetBackgroundColor(normal_bg);

        text_color.setColorForStates(wxColour(102, 102, 102), 0);
    }
    Refresh();
}

void DeviceButton::SetStateText(const wxString &text)
{
    m_state_text = text;
    Refresh();
}

void DeviceButton::SetProgressText(const wxString &text)
{
    m_progress_text = text;
    Refresh();
}

void DeviceButton::SetNameText(const wxString &text)
{
    m_name_text = text;
    Refresh();
}

void DeviceButton::SetIPText(const wxString &text)
{
    m_ip_text = text;
    Refresh();
}

void DeviceButton::Rescale()
{
/*    if (this->active_icon.bmp().IsOk())
        this->active_icon.msw_rescale();

    if (this->inactive_icon.bmp().IsOk())
        this->inactive_icon.msw_rescale();

*/
    messureSize();
}

void DeviceButton::paintEvent(wxPaintEvent &evt)
{
    // depending on your system you may need to look at double-buffered dcs
    wxPaintDC dc(this);
    render(dc);
}

/*
 * Here we do the actual rendering. I put it in a separate
 * method so that it can work no matter what type of DC
 * (e.g. wxPaintDC or wxClientDC) is used.
 */
void DeviceButton::render(wxDC &dc)
{
    StaticBox::render(dc);
    int states = state_handler.states();
    wxSize size = GetSize();
    dc.SetBrush(*wxTRANSPARENT_BRUSH);
    wxSize szIcon;
    wxSize szContent = textSize;

    ScalableBitmap icon;
    if (m_selected || ((states & (int)StateColor::State::Hovered) != 0))
        icon = active_icon;
    else
        icon = inactive_icon;

    wxRect rcContent = {{0, 0}, size};
    wxSize offset    = (size - szContent) / 2;
    if (offset.x < 0)
        offset.x = 0;
    rcContent.Deflate(offset.x, offset.y);

    if (GetLabel() == "") {
        // y20
        dc.DrawBitmap(icon.bmp(), rcContent.x/2, rcContent.y/2 - 2);
    }
    // y2
    else if (m_ip_text == "" && m_name_text == "") {
        if (m_isSimpleMode) {
            dc.SetFont(wxFont(9, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_BOLD));
        } else {
            dc.SetFont(wxFont(11, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_BOLD));
        }
        dc.SetTextForeground(text_color.colorForStates(states));
        dc.DrawText(GetLabel(), rcContent.x / 2, size.y/2 - dc.GetTextExtent(GetLabel()).y / 2);
    }
    else if (m_isSimpleMode) {
        //y76
        dc.SetFont(wxFont(10, wxFONTFAMILY_SWISS, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL, false, "Microsoft YaHei"));
        if (m_isSelected) {
            dc.SetTextForeground(wxColour(68, 121, 251));
        } else {
            dc.SetTextForeground(wxColour(196, 196, 196));
        }

        //cj_3
        const wxString state_text = m_state_text.Lower();
        const bool is_online = !state_text.empty() && state_text != "offline" && state_text != "error" && state_text != "unauthorized";
        const wxColour dot_color = is_online ? wxColour(0, 204, 102) : wxColour(166, 166, 166);
        dc.SetBrush(wxBrush(dot_color));
        dc.SetPen(wxPen(dot_color));
        dc.DrawCircle(14, rcContent.y + 15, 3);

        dc.DrawText(m_name_text, 32, rcContent.y+5);
        
        //cj_2
//         if (m_isSelected) {
//             dc.SetBrush(wxBrush(wxColour(68, 121, 251)));
//             dc.SetPen(wxPen(wxColour(68, 121, 251)));
//             //dc.DrawRectangle(0, 0, 10, 49);
//             dc.DrawRoundedRectangle(-10, 0, 15, 49, 4.0);
//         } 

    } else {

         dc.DrawBitmap(icon.bmp(), 10, (GetSize().GetHeight() - icon.GetBmpHeight()) / 2);

         dc.SetFont(wxFont(15, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_BOLD));
         dc.SetTextForeground(wxColour(230, 230, 230));
         dc.DrawText(m_name_text, 10 + icon.GetBmpWidth() + 10, rcContent.y-30);
         dc.SetFont(wxFont(10, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_BOLD));
         dc.SetTextForeground(wxColour(174, 174, 174));

         dc.DrawText("IP:" + m_ip_text, 10 + icon.GetBmpWidth() + 10, rcContent.y);

         wxBitmap m_bitmap_state = create_scaled_bitmap("printer_state", this, 20);
         dc.DrawBitmap(m_bitmap_state, 10 + icon.GetBmpWidth() + 10, rcContent.y + m_bitmap_state.GetScaledWidth(), true);

         dc.SetFont(wxFont(10, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_BOLD));
         dc.SetTextForeground(wxColour(174, 174, 174));

         dc.DrawText(m_state_text, 10 + icon.GetBmpWidth() + m_bitmap_state.GetScaledWidth() + 15,
                     rcContent.y + m_bitmap_state.GetScaledWidth() + (m_bitmap_state.GetScaledWidth() - dc.GetTextExtent(m_state_text).y) / 2);
         if (m_state_text == "printing") {
             dc.SetFont(wxFont(10, wxFONTFAMILY_DEFAULT, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_BOLD));
             dc.SetTextForeground(wxColour(33, 148, 239));
             dc.DrawText(m_progress_text, 10 + icon.GetBmpWidth() + m_bitmap_state.GetScaledWidth() + 77,
                         rcContent.y + m_bitmap_state.GetScaledWidth() + (m_bitmap_state.GetScaledWidth() - dc.GetTextExtent(m_progress_text).y) / 2+2);
         }
         int dotRadius = 4;
         int dotX      = size.x - dotRadius - 10;
         int dotY      = 10;
         if (m_isSelected) {
             dc.SetBrush(wxBrush(wxColour(68, 121, 251)));
             dc.SetPen(wxPen(wxColour(68, 121, 251)));
         } else {
             dc.SetBrush(wxBrush(wxColour(26, 26, 28)));
             dc.SetPen(wxPen(wxColour(26, 26, 28)));
         }
         dc.DrawCircle(dotX, dotY, dotRadius);

    }
}

void DeviceButton::messureSize()
{
    wxClientDC dc(this);
    textSize = dc.GetTextExtent(GetLabel());
    if (minSize.GetWidth() > 0) {
        wxWindow::SetMinSize(minSize);
        return;
    }
    wxSize szContent = textSize;
    if (this->active_icon.bmp().IsOk()) {
        if (szContent.y > 0) {
            //QDS norrow size between text and icon
            szContent.x += 5;
        }
        wxSize szIcon = this->active_icon.GetBmpSize();
        szContent.x += szIcon.x;
        if (szIcon.y > szContent.y)
            szContent.y = szIcon.y;
    }
    wxSize size = szContent + paddingSize * 2;
    if (m_isSimpleMode && m_ip_text != "")
        size.x = 218;
    else if (m_ip_text != "")
        size.x = 290;
    if (minSize.GetHeight() > 0)
        size.SetHeight(minSize.GetHeight());

        wxWindow::SetMinSize(size);

}

void DeviceButton::mouseDown(wxMouseEvent &event)
{
    event.Skip();
    pressedDown = true;
    if (canFocus)
        SetFocus();
        CaptureMouse();
}

void DeviceButton::mouseReleased(wxMouseEvent &event)
{
    event.Skip();
    if (pressedDown) {
        pressedDown = false;
        if (HasCapture())
            ReleaseMouse();
        if (wxRect({0, 0}, GetSize()).Contains(event.GetPosition()))
            sendButtonEvent();
    }
}

void DeviceButton::mouseCaptureLost(wxMouseCaptureLostEvent &event)
{
    wxMouseEvent evt;
    mouseReleased(evt);
}

void DeviceButton::keyDownUp(wxKeyEvent &event)
{
    if (event.GetKeyCode() == WXK_SPACE || event.GetKeyCode() == WXK_RETURN) {
        wxMouseEvent evt(event.GetEventType() == wxEVT_KEY_UP ? wxEVT_LEFT_UP : wxEVT_LEFT_DOWN);
        event.SetEventObject(this);
        GetEventHandler()->ProcessEvent(evt);
        return;
    }
    if (event.GetEventType() == wxEVT_KEY_DOWN &&
        (event.GetKeyCode() == WXK_TAB || event.GetKeyCode() == WXK_LEFT || event.GetKeyCode() == WXK_RIGHT 
        || event.GetKeyCode() == WXK_UP || event.GetKeyCode() == WXK_DOWN))
        HandleAsNavigationKey(event);
    else
        event.Skip();
}

void DeviceButton::sendButtonEvent()
{
    wxCommandEvent event(wxEVT_COMMAND_BUTTON_CLICKED, GetId());
    event.SetEventObject(this);
    GetEventHandler()->ProcessEvent(event);
}

#ifdef __WIN32__

WXLRESULT DeviceButton::MSWWindowProc(WXUINT nMsg, WXWPARAM wParam, WXLPARAM lParam)
{
    if (nMsg == WM_GETDLGCODE) { return DLGC_WANTMESSAGE; }
    if (nMsg == WM_KEYDOWN) {
        wxKeyEvent event(CreateKeyEvent(wxEVT_KEY_DOWN, wParam, lParam));
        switch (wParam) {
        case WXK_RETURN: { // WXK_RETURN key is handled by default button
            GetEventHandler()->ProcessEvent(event);
            return 0;
        }
        }
    }
    return wxWindow::MSWWindowProc(nMsg, wParam, lParam);
}

#endif

bool DeviceButton::AcceptsFocus() const { return canFocus; }
