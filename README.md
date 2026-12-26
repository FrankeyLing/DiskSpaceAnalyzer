# DiskSpaceAnalyzer

DiskSpaceAnalyzer 是 Windows 和 Linux 上的原生桌面程序。打开一个目录后，程序会按占用空间从大到小列出文件和子目录。双击子目录就能继续往下查，也可以多选条目后移入回收站。

## Linux 版

### Ubuntu 上的构建和安装

Ubuntu 24.04 用户可以在仓库根目录运行以下命令。程序使用系统的桌面控件，扫描时需要 Linux 5.8 或更新版本提供的挂载点编号。

```sh
sudo apt install build-essential pkg-config libgtk-3-dev
make -j4
./build/disk-space-analyzer "$HOME"
```

如果希望从应用菜单启动程序，可以安装到个人目录。

```sh
make install PREFIX="$HOME/.local"
```

运行 `make deb` 会在 `build/` 下生成适用于当前架构的安装包。打包工具会按本机的动态库版本生成依赖清单。

### 目录浏览和文件操作

程序默认打开主目录。地址栏接受绝对路径、相对于当前目录的路径和以 `~/` 开头的路径。每个标签页都会独立扫描目录，点窗口底部的停止按钮就可以保留当前结果。状态栏会标出未完成的扫描、读取错误数和跳过的挂载点数。

| 操作 | 用途 |
| --- | --- |
| `Ctrl+L`、`Alt+Up`、`F5` | 选中地址栏、返回上级、重新扫描 |
| `Ctrl+T`、`Ctrl+Tab`、`Ctrl+W` | 新建、切换、关闭标签页 |
| 单击列标题 | 按该列排序，再次单击就会反转顺序 |
| 右键单击目录 | 在新标签页、新窗口、终端或文件管理器中打开 |
| `Ctrl+C`、`Alt+Enter` | 复制所选路径、查看选中项的字节数和读取错误 |
| `F2` | 重命名一个条目，目标名称已存在时会取消操作 |
| `Delete` | 把选中项移入桌面回收站。如果回收站不可用，程序会报告失败并保留原文件 |
| `Shift+Delete` | 列出所有选中路径，确认后永久删除。删除过程中如果出现错误，已经删除的文件无法恢复 |

### 磁盘占用和表观大小

文件系统通常不会给稀疏文件中尚未写入的部分分配磁盘块，所以一个长度为 8,589,934,592 字节的稀疏文件可能只占几个磁盘块。列表中的三列可以帮助辨认这种情况。

| 列名 | 计算方法 |
| --- | --- |
| On disk | 按文件系统报告的已分配块数计算，包含子目录自身占用的空间 |
| Share | 该行占用的磁盘空间占当前列表总计的比例 |
| Apparent size | 普通文件和符号链接自身的长度之和 |

同一份文件可以通过硬链接出现在多个目录中。程序会按当前目录下各项名称的原始字节排序，只把文件大小计入排在最前面的那一项。列表中重复的硬链接会显示 `Counted`。只要其他硬链接仍然存在，删除一个文件名就不会释放这份文件的数据块。

扫描器会跳过嵌套挂载点，包括同一文件系统内的绑定挂载。双击挂载目录就可以单独扫描它。程序也不会沿着子目录中的符号链接继续扫描，所以指向上级的链接不会造成循环。

### 终端报告

没有图形桌面时，可以直接运行下面的命令。

```sh
./build/disk-space-analyzer --scan /usr/share
```

每行依次列出已分配字节数、表观字节数、读取错误数、跳过的挂载点数、类型和名称，字段间用制表符分隔。最后一行是合计。名称中的反斜杠会写成 `\\`，换行等控制字符和无法解码的字节会写成 `\x0A` 这样的形式。

退出码为 `0` 表示扫描完成，`1` 表示参数错误或无法读取起始目录，`2` 表示部分子项读取失败。遇到读取错误时，结果中会缺少无法访问的文件。

程序只汇总列表中的子项。用 Ubuntu 24.04 的 `du -sx -B1` 核对时，要从它的结果中扣除起始目录自身的磁盘占用。下面的命令可以核对没有嵌套挂载点的目录。

```sh
dir=/usr/share
echo "$(( $(du -sx -B1 "$dir" | cut -f1) - $(stat -c %b "$dir") * 512 ))"
du -sx --apparent-size -B1 "$dir"
```

### Linux 自动测试

在 Ubuntu 上可以用以下命令安装窗口测试工具并运行全部测试。

```sh
sudo apt install dbus-daemon xvfb xauth xdotool xclip
make check
```

测试会在临时目录中创建稀疏文件、硬链接、符号链接和多层子目录。窗口测试会启动独立的虚拟显示器，并在隔离的回收站中验证批量删除。测试结束后会清理这些临时文件。

## Windows 版

Windows 版可以直接运行单个 `DiskSpaceAnalyzer.exe` 文件。下面的操作说明、构建脚本和自测参数适用于 Windows。

## 它解决什么问题

系统自带的资源管理器只能告诉你文件夹有多大，却不能告诉你这层目录里到底是谁在吃空间。你点开一个 300 GB 的文件夹，看到十几个子目录，得一个个右键属性才能判断该删哪个。

这个程序把当前目录的每个子项折叠成一行：名字、总大小、类型、修改时间。大小是递归算出来的，包含所有后代文件。点一下"大小"列排序，最大的就在最上面。

## 界面与操作

窗口从上到下是四部分：标签栏、地址栏（含浏览、上一级、刷新按钮）、文件列表、状态栏。每个标签是独立的目录视图，可以同时开着几个目录各自扫描；关掉标签只是取消它的扫描，不会影响其他标签。

| 操作 | 效果 |
| --- | --- |
| 标签栏右侧 `+` | 新开一个标签（从当前目录开始） |
| `Ctrl`+`T` | 同上，新开标签 |
| `Ctrl`+`W` | 关闭当前标签；关掉最后一个标签即关闭窗口 |
| `Ctrl`+`Tab` / `Ctrl`+`Shift`+`Tab` | 切到下一个 / 上一个标签 |
| `Ctrl`+`1`..`9` | 直接跳到第 N 个标签 |
| `Ctrl`+滚轮 | 切换标签 |
| 标签右键 | 新建标签、关闭标签、关闭其他标签、在该目录新开窗口 |
| 地址栏输入路径回车 | 跳到该目录 |
| 列表里双击文件夹 | 进入该文件夹 |
| `Backspace` | 回到上一级（等价于"上一级"按钮） |
| 列标题单击 | 按该列排序，再点一次切换升序降序 |
| 右键条目 | 打开上下文菜单（见下） |
| `Delete` | 把选中项删到回收站（多选时全部删） |
| `Shift`+`Delete` | 永久删除选中项（多选时全部删） |

上下文菜单分两类。文件夹上有：打开、在新标签页中打开、在新窗口中打开、在资源管理器中打开、在此处打开命令提示符、在此处打开 PowerShell、删除（回收站）、永久删除、重命名、属性、复制路径、复制名称。文件上少了两个"在此处打开"的项，多一个"在资源管理器中显示"。

**多选操作**：按住 `Ctrl` 或 `Shift` 选中多项后再右键——如果右键落在已选中的条目上，选区保持不变，菜单里的删除（回收站/永久删除）、复制路径、复制名称、属性都作用于全部选中项；右键落在未选中的条目上则选区收缩为这一项。"永久删除"多选时只弹一次确认框，列出要删的条目，确认后一起删；重命名只在单选时出现。

"在新窗口中打开"会启动一个独立的本程序进程，并直接定位到选中的文件夹，原来的窗口保持不动。两个窗口互不影响，可以同时盯着两棵不同的目录树。"在新标签页中打开"则在当前窗口开一个新标签指向该目录。

状态栏实时显示三件事：已扫描的目录数占总数（`Scanning 12 / 340`）、条目总数、累计总大小，以及文件夹与文件的分别计数。扫描在后台多线程进行，界面不会卡住，结果边扫边出。

## 扫描行为

进入一个目录时，程序先同步枚举出直接子项，这步很快，列表立刻就有内容。随后每个子文件夹进入任务队列，由工作线程递归累加大小。

线程数取 `std::thread::hardware_concurrency()`，上限 32，且不超过任务数。一次扫描是一个独立的会话对象，所有工作线程共享它的所有权；导航到别处时旧会话只是被取消，线程自然退出，不存在访问已释放内存的窗口。

有几类目录会被跳过，因为遍历它们要么没权限、要么会走出本卷范围、要么全是系统链接造成重复计数：

```
System Volume Information   $Recycle.Bin   $WinREAgent   Recovery
Config.Msi   MSOCache   $WINDOWS.~BT   $Windows.~WS   WindowsApps   WinSxS
```

重解析点（符号链接、目录联接）同样跳过，否则一个指向父目录的联接会让扫描无限递归。

**因此扫描总计不等于卷的已用空间。** 被跳过的目录、以及没有权限读取的目录，其大小都不计入。要判断一个卷的真实占用，得另外看系统报告的数字。

## 构建

源码是纯 C++17 加 Win32 API，六个 `.cpp` 手工用 `cl.exe` / `link.exe` 编译，没有 `.sln` / `.vcxproj`。依赖库：`user32` `gdi32` `comctl32` `shell32` `shlwapi` `ole32` `oleaut32` `uuid` `advapi32` `kernel32`。

需要 Visual Studio 2022 的 C++ 工具链。仓库里三个脚本都没能在只装了 **BuildTools**（而非 Community）的机器上直接跑通：

- `build.ps1` 和 `build.cmd` 把工具链路径写死成 `...\2022\Community\VC\Tools\MSVC`，Community 不存在时报 `No MSVC found`。
- `build-vs.cmd` 想用 `vswhere.exe` 自动定位，但调用时没加 `-products *`。vswhere 默认只报 Community 和 Professional 一类的产品，BuildTools 不在其中，于是它输出空、脚本报 `vswhere did not find Visual Studio`。

装的是 BuildTools 的话，先确认 `vcvars64.bat` 的位置：

```cmd
"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
```

拿到安装根目录后，照着下面的命令编译（把第一行的路径换成你的）。这是交互式 `cmd` 里逐行执行的写法，存成 `.cmd` 文件跑的话把 `%S` 写成 `%%S`：

```cmd
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
mkdir out & cd out
set CFLAGS=/nologo /c /EHsc /EHa /std:c++17 /O2 /Oi /GL /Gy /GR- /W3 /utf-8 /DUNICODE /D_UNICODE /DWIN32 /D_WIN32 /DNDEBUG /DWINVER=0x0601 /D_WIN32_WINNT=0x0601
for %S in (main MainWindow TabBar DirScanner FileUtils SelfTest) do cl.exe %CFLAGS% ..\src\%S.cpp /Fo%S.obj
link.exe /nologo /MACHINE:X64 /SUBSYSTEM:WINDOWS /LTCG /OPT:REF /OPT:ICF /OUT:DiskSpaceAnalyzer.exe main.obj MainWindow.obj TabBar.obj DirScanner.obj FileUtils.obj SelfTest.obj user32.lib gdi32.lib comctl32.lib shell32.lib shlwapi.lib ole32.lib oleaut32.lib uuid.lib advapi32.lib kernel32.lib
```

产物约 390 KB，静态链接 C 运行时，拷到任何 64 位 Windows 上双击即可运行。

## 自测

程序内置一套窗口级自测，不依赖外部框架。以 `/test` 参数启动：

```cmd
DiskSpaceAnalyzer.exe /test
```

它会在 exe 同级目录找 `FixtureTest` 作为测试夹具，依次验证默认路径、目录枚举、导航、返回、刷新、路径规范化、非法路径处理、15 次连续快速切换不崩溃、新增文件后刷新能看见、"在新窗口中打开"确实拉起了第二个进程、标签的新建/切换/关闭，以及多选后 `Delete` 会把选中的三个文件全部删掉。结果写到 `%TEMP%\DSATestResults.log`，同时也打到控制台。

跑自测需要自备夹具目录，至少含 6 个条目（例如 `Alpha/`、`Beta/` 两个子目录加四个文件）。夹具不足 6 项时 `T14_FixtureRefresh` 会失败，因为它预期新增一个文件后总数达到 6。

`probe*.ps1` 和 `test-gui.ps1` 是从外部进程驱动窗口的脚本，用于开发时排查问题。它们默认在脚本所在目录找 exe 和夹具，放在别处时用 `-Exe`、`-Fixture` 覆盖。

还有一个外部回归工具 `tools/menu_regression.cpp`，专门守右键菜单的重复弹出问题（见下方"已修复的缺陷"）。它必须从外部驱动，因为模态菜单循环在程序自己的消息泵里复现不出来：

```cmd
cl /nologo /EHsc /std:c++17 /O2 /DUNICODE /D_UNICODE ^
   tools\menu_regression.cpp /Fe:menu_regression.exe user32.lib comctl32.lib
menu_regression.exe 0     :: 0 = Open，1 = Open in New Window，2 = Open in Explorer
```

它用真实鼠标事件打开菜单、再用真实左键点掉某一项，然后轮询菜单是否会再次出现。期望输出 `MENUS_OPEN=1`、`REAPPEAR_SAMPLES=0`、`RUN1_RESULT=CLEAN`。

## 命令行

```cmd
DiskSpaceAnalyzer.exe                     :: 从 exe 所在盘符的根目录开始
DiskSpaceAnalyzer.exe "D:\Some Folder"    :: 从指定目录开始
DiskSpaceAnalyzer.exe /test               :: 跑内置自测
```

目录参数可以带引号也可以不带；带引号时后面的内容会被忽略，方便以后追加开关。路径不存在时回退到默认起始目录，不会报错退出。这个参数是"在新窗口中打开"的实现基础——父进程用 `CreateProcessW` 拉起自己的一个副本，把目标目录作为参数传过去。

## 已修复的缺陷

**1.2.0 — 多选后右键删除只作用于一项。** 右键命中某行时无条件把选区收缩成这一行，菜单命令又只拿单个路径，所以选中多项后点"永久删除/删除"实际只删了鼠标焦点那一项，其余选中项留在原地。修法：右键落在已选中条目上时保留整个选区；菜单打开前把全部选中项的快照（路径、名称、是否目录）交给命令；删除走一次 `SHFileOperation` 批量处理，永久删除只弹一次确认框；复制路径/名称逐行拼接；属性调用多选属性表。键盘 `Delete` 与 `Shift`+`Delete` 走同一套路径，选几个删几个。

**1.1.3 — 多选右键菜单只作用于焦点项。** 与上面同一根因的早期修复（保留选区 + 批量删除），1.2.0 在其上补齐了多选属性、在新标签页打开、进度/标签整合。

**1.1.2 — 右键菜单可能作用到错误的条目。** 菜单记录的是行号，而不是条目本身。背景扫描结束时 `OnScanComplete` 会调用 `SortItems` 重排列表，而此时菜单可能还开着；等你点"删除"，那个行号已经指向另一个条目了。删错文件这类后果不可逆，所以按数据完整性问题处理。

修法是打开菜单前就把条目的路径、名称、是否目录复制出来，命令一律按路径执行，不再回头读列表。会改变磁盘内容的命令（删除、永久删除、属性、在资源管理器中打开）执行前重新检查路径是否还存在，消失了就只报告不动手；重命名需要在列表里定位，改为按路径反查当前行号，找不到就放弃。键盘的 `Delete` 与 `F2` 走同一套逻辑。

**1.1.1 — 右键菜单点掉之后又自己弹回来。** 右键单击一次，列表控件既发 `NM_RCLICK` 通知、又发 `WM_CONTEXTMENU` 消息，两条路径各建了一个菜单。你左键点掉第一个菜单的瞬间，第二条消息被处理，第二个菜单立刻补上，看起来就是"菜单闪了一下又出来"。修法是删掉 `NM_RCLICK` 分支只留 `WM_CONTEXTMENU`（它同时覆盖键盘的菜单键），再加一个 `m_menuOpen` 重入标记，挡住极少数仍会重复投递的消息。

**1.1.0 — 右键菜单所有项都点不动。** `TrackPopupMenu` 的返回值被丢弃，窗口又没收到 `WM_COMMAND`，命令从未分发。改用 `TPM_RETURNCMD` 取回菜单项 id 直接执行。

这些 bug 都只有真实鼠标操作才会暴露，用 `PostMessage` 模拟点击看不出来。验证改成了用 `SendInput` 产生真实鼠标事件，见 `tools/menu_regression.cpp`。

## 已知限制

- 只对**当前展开的这一层**做递归统计，不会预先算出整棵树的树状图；要看深层占用得逐层进入。
- 大小计算扫的是文件系统元数据，单个几百万文件的目录会明显变慢。
- 没有权限的目录静默跳过，不报告"有多少空间没能统计"。
- 删除操作直接调 `SHFileOperation` / `DeleteFile`，不经过回收站的卷影副本；永久删除不弹二次确认以外的保护。
- 界面只有英文，字符串写死在源码里。
- 每个标签只保留最近一次浏览的目录，没有后退/前进历史栈。

## 许可

MIT，见 [LICENSE](LICENSE)。
