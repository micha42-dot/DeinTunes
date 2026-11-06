Option Explicit
Dim shell, files, root, built, deployed, executable, command, argument
Set shell = CreateObject("WScript.Shell")
Set files = CreateObject("Scripting.FileSystemObject")
root = files.GetParentFolderName(WScript.ScriptFullName)
built = files.BuildPath(root, "cpp\build-Qt-Release\deintunes-desktop.exe")
deployed = files.BuildPath(root, "cpp\build-Qt-Release\app\DeinTunes.exe")
' A deployment can be older than the last build. Starting the newer of the two keeps
' a fresh build visible instead of running a stale copy.
executable = ""
If files.FileExists(built) Then executable = built
If files.FileExists(deployed) Then
    If executable = "" Then
        executable = deployed
    ElseIf files.GetFile(deployed).DateLastModified > files.GetFile(built).DateLastModified Then
        executable = deployed
    End If
End If
If executable = "" Then
    MsgBox "Die C++-Datenbankansicht wurde noch nicht gebaut. Siehe cpp\DESKTOP-PLAN.md.", vbInformation, "DeinTunes"
    WScript.Quit 1
End If
command = Chr(34) & executable & Chr(34)
For Each argument In WScript.Arguments
    command = command & " " & Chr(34) & Replace(argument, Chr(34), Chr(34) & Chr(34)) & Chr(34)
Next
shell.Run command, 1, False
