Attribute VB_Name = "RetroWrite"
' RetroWrite.bas - write Outlook mail in RetroWrite (an Outlook VBA macro)
'
' Import this module in Outlook (Alt+F11 opens the VBA editor; File > Import File...), then put
' the macro EditInRetroWrite on the Quick Access Toolbar or the ribbon of the message window
' (File > Options > Quick Access Toolbar > Choose commands from: Macros). Macros must be allowed:
' File > Options > Trust Center > Trust Center Settings > Macro Settings.
'
' In a new message, a reply, a forward - or a reply in the reading pane - run the macro: the
' message opens in RetroWrite with the quoted thread read-only; write, and
'   F7 / Alt+X / the look's exit, or Ctrl+Shift+Enter   puts your text into the message
'   Ctrl+Shift+S                                        puts it in and sends the message
'   closing RetroWrite without saving                   leaves the message as it was
' Your text goes in above the quoted thread, which Outlook keeps exactly as it was, formatting and
' all; bold, italic, lists and links (or *bold* and _italic_ typed in plain text) come through.
Option Explicit

' where RetroWrite is, and the look to write in (empty: the look last used for mail)
Private Const LOOK As String = ""      ' for example "/wp" "/wp51" "/tc" "/ws" "/word" "/edit"

Private Function RetroWritePath() As String
    Dim p As String
    p = Environ("LOCALAPPDATA") & "\Programs\RetroWrite\RetroWrite.exe"
    If Dir(p) = "" Then p = Environ("USERPROFILE") & "\RetroWrite\RetroWrite.exe"
    RetroWritePath = p
End Function

Private Sub WriteUtf8(ByVal path As String, ByVal text As String)
    Dim s As Object
    Set s = CreateObject("ADODB.Stream")
    s.Type = 2
    s.Charset = "utf-8"
    s.Open
    s.WriteText text
    s.SaveToFile path, 2
    s.Close
End Sub

Private Function ReadUtf8(ByVal path As String) As String
    Dim s As Object
    Set s = CreateObject("ADODB.Stream")
    s.Type = 2
    s.Charset = "utf-8"
    s.Open
    s.LoadFromFile path
    ReadUtf8 = s.ReadText
    s.Close
End Function

Private Function Arg(ByVal t As String) As String
    Arg = """" & Replace(t, """", "'") & """"
End Function

Public Sub EditInRetroWrite()
    Dim item As Object, doc As Object
    On Error Resume Next
    If TypeName(Application.ActiveWindow) = "Inspector" Then
        Set item = Application.ActiveInspector.CurrentItem
        Set doc = Application.ActiveInspector.WordEditor
    Else
        Set item = Application.ActiveExplorer.ActiveInlineResponse
        Set doc = Application.ActiveExplorer.ActiveInlineResponseWordEditor
    End If
    On Error GoTo 0
    If item Is Nothing Then
        MsgBox "Open a message - or start a reply - first.", vbInformation, "RetroWrite"
        Exit Sub
    End If
    If TypeName(item) <> "MailItem" Then
        MsgBox "RetroWrite edits mail messages.", vbInformation, "RetroWrite"
        Exit Sub
    End If
    Dim rw As String
    rw = RetroWritePath()
    If Dir(rw) = "" Then
        MsgBox "RetroWrite.exe was not found at" & vbCrLf & rw & vbCrLf & vbCrLf & _
               "Install it with ""RetroWrite.exe /install"", or change RetroWritePath in the macro.", vbExclamation, "RetroWrite"
        Exit Sub
    End If

    ' the message as text, in a folder of its own
    Dim folder As String, f As String
    folder = Environ("TEMP") & "\RetroWrite-Outlook"
    If Len(Dir(folder, vbDirectory)) = 0 Then MkDir folder
    f = folder & "\Message.txt"
    On Error Resume Next
    Kill folder & "\Message.*"
    On Error GoTo 0
    WriteUtf8 f, item.Body

    Dim cmd As String, code As Long
    cmd = """" & rw & """ /wait /html " & LOOK & " /subject " & Arg(item.Subject) & " /to " & Arg(item.To) & " " & Arg(f)
    code = CreateObject("WScript.Shell").Run(cmd, 1, True)   ' 0 saved, 3 saved: send it, 1 not saved
    If code <> 0 And code <> 3 Then Exit Sub

    Dim html As String, quoteFile As String, quoteLine As String
    html = folder & "\Message.html"
    quoteFile = folder & "\Message.quote"
    If item.BodyFormat = 1 Or doc Is Nothing Then          ' olFormatPlain: the whole text
        item.Body = ReadUtf8(f)
    Else
        ' HTML or rich text: your part replaces what was above the quoted thread
        Dim endPos As Long, fr As Object, r As Object
        endPos = doc.Content.End
        If Len(Dir(quoteFile)) > 0 Then
            quoteLine = Trim(ReadUtf8(quoteFile))
            If Len(quoteLine) > 40 Then quoteLine = Left(quoteLine, 40)
            Set fr = doc.Content
            With fr.Find
                .ClearFormatting
                .Text = quoteLine
                .MatchCase = True
                .Forward = True
                .Wrap = 0
                If .Execute Then
                    endPos = fr.Start
                Else
                    endPos = -1
                End If
            End With
            ' Outlook's line above "From:" belongs to the thread too
            If endPos > 0 Then
                Set r = doc.Range(endPos, endPos)
                r.MoveStart 4, -1                                  ' wdParagraph
                If Len(Trim(Replace(Replace(r.Text, vbCr, ""), Chr(11), ""))) = 0 Then endPos = r.Start
            End If
        End If
        If endPos < 0 Then
            MsgBox "RetroWrite couldn't find where the quoted thread starts, so your text was put at the top" & _
                   " and the old text left below it.", vbInformation, "RetroWrite"
            endPos = 0
            Set r = doc.Range(0, 0)
        Else
            Set r = doc.Range(0, endPos)
        End If
        If r.End > r.Start Then r.Delete
        r.InsertFile html
    End If
    If code = 3 Then item.Send
End Sub
