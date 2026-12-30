# Shape Machine Git Gracious

Enable **Shape Machine Git Gracious** in **Settings → Configure Kate → Plugins**, then open **Git Gracious** in Kate’s sidebar. The plugin runs the system `git` and uses Git’s existing configuration, identity, hooks, and signing settings.

Click **Select Repository Folder…** in the toolbar and choose a Git worktree root or a folder containing worktrees. Worktrees appear as separate top-level rows, including worktrees nested on disk. Each row shows the checked-out branch and has sections for **Staged**, **Unstaged**, **Untracked**, and **Conflicts**. Files show their names first, with repository-relative directories beside them and compact Git status codes at the right. Hover a row for its full path or status. The selection applies to the current panel until you choose another folder or close the Kate window. With the panel visible, Git status updates periodically. Use **Refresh** to discover newly added or removed repositories.

Open the arrow next to **Select Repository Folder…** for **Filesystem Bookmarks** and **Recent Repository Folders**. Bookmarks to local Git worktree roots appear in their original bookmark folders and subfolders. The recent list remembers the last 10 distinct folders opened successfully, including folders containing multiple repositories, across Kate restarts.

- Double-click a file or press **Enter** to open its diff in a Kate editor tab. **Side by Side** is the default, with aligned changes and synchronized vertical scrolling. Use **Unified** on the tab toolbar to see the Git patch. Conflict diffs compare Git’s *ours* version with the saved working tree. A partially staged file appears in both **Staged** and **Unstaged**, with a separate comparison for each section.
- Select files or a section and use **Stage** or **Unstage** in the toolbar or context menu. A selection can include several files in the same repository.
- Select the repository or one of its entries, choose **Commit…**, and enter a message. The commit includes all staged changes in the selected repository.
