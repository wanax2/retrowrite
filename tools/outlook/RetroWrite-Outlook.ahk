; RetroWrite-Outlook.ahk - write Outlook mail in RetroWrite (AutoHotkey v2)
;
; In an Outlook message (a new mail, a reply, or the reply in the reading pane),
; press Ctrl+Alt+E. The text goes to RetroWrite through the clipboard; you edit
; it in your look, and the look's exit key (F7 in WordPerfect, Alt+X in Turbo C,
; F3 E in the Norton Editor ...) or Ctrl+Shift+Enter saves it and puts it back
; in the message; Ctrl+Shift+S puts it back and sends the message. Close
; RetroWrite's window without saving and the message is left as it was.
;
; The VBA macro RetroWrite.bas does the same from inside Outlook and keeps a
; formatted quoted thread exactly as it was; this script needs no macros.
;
; With text selected, only the selection is edited (handy to keep a formatted
; quoted thread untouched); with nothing selected, the whole body is.
#Requires AutoHotkey v2.0
#SingleInstance Force

; where RetroWrite is: installed ("RetroWrite.exe /install"), or beside this script
RW := EnvGet("LOCALAPPDATA") "\Programs\RetroWrite\RetroWrite.exe"
if !FileExist(RW)
    RW := A_ScriptDir "\RetroWrite.exe"

LOOK := ""      ; the look to write in (empty: the one last used for mail): /wp /wp51 /tc /ws /word /edit ...
HTML := true    ; put bold, italic, underline, lists and links back as HTML

#HotIf WinActive("ahk_exe OUTLOOK.EXE")
^!e:: EditInRetroWrite()
#HotIf

EditInRetroWrite() {
    win := WinExist("A")
    before := ClipboardAll()            ; the clipboard as it was, put back at the end
    A_Clipboard := ""
    Send "^c"                           ; a selection?
    whole := !ClipWait(0.4)
    if whole {
        Send "^a^c"                     ; no: the whole body
        ClipWait(1)                     ; a new, empty mail copies nothing: that's fine
    }
    ; the subject from the window title ("Re: Slides - Message (HTML)")
    subject := RegExReplace(WinGetTitle(win), " - (Message|Nachricht|Message \(.*\)).*$")
    subject := StrReplace(subject, '"', "'")
    code := RunWait('"' RW '" /clip ' (HTML ? "/html " : "") LOOK ' /subject "' subject '"')
    WinActivate win
    WinWaitActive win, , 2
    if (code = 0 or code = 3) {         ; saved: the edited text is on the clipboard
        if whole
            Send "^a"
        Send "^v"
        Sleep 600                       ; let Outlook take the paste before the clipboard changes back
        if (code = 3)                   ; Ctrl+Shift+S: send it
            Send "!s"
    }
    A_Clipboard := before
}
