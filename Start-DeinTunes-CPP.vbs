Option Explicit
Dim shell, files, root, deployed, command, argument
Set shell = CreateObject("WScript.Shell")
Set files = CreateObject("Scripting.FileSystemObject")
root = files.GetParentFolderName(WScript.ScriptFullName)
deployed = files.BuildPath(root, "cpp\build-Qt-Release\app\DeinTunes.exe")
If Not files.FileExists(deployed) Then
    MsgBox "DeinTunes wurde noch nicht bereitgestellt. Siehe Start unter Windows in README.md.", vbInformation, "DeinTunes"
    WScript.Quit 1
End If
command = Chr(34) & deployed & Chr(34)
For Each argument In WScript.Arguments
    command = command & " " & Chr(34) & Replace(argument, Chr(34), Chr(34) & Chr(34)) & Chr(34)
Next
shell.Run command, 1, False
