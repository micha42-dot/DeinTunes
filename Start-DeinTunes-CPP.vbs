Option Explicit
Dim shell, files, root, executable, command, argument
Set shell = CreateObject("WScript.Shell")
Set files = CreateObject("Scripting.FileSystemObject")
root = files.GetParentFolderName(WScript.ScriptFullName)
executable = files.BuildPath(root, "cpp\build-Qt-Release\app\DeinTunes.exe")
If Not files.FileExists(executable) Then
    MsgBox "Die C++-Datenbankansicht wurde noch nicht gebaut. Siehe cpp\DESKTOP-PLAN.md.", vbInformation, "DeinTunes"
    WScript.Quit 1
End If
command = Chr(34) & executable & Chr(34)
For Each argument In WScript.Arguments
    command = command & " " & Chr(34) & Replace(argument, Chr(34), Chr(34) & Chr(34)) & Chr(34)
Next
shell.Run command, 1, False
