// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import 'package:material_ui/material_ui.dart';

import '../models/video_source.dart';

/// Source selection panel supporting Network URL, Local File, and Bundled Asset
/// video sources with inline validation.
class SourceSelector extends StatefulWidget {
  /// Creates a [SourceSelector].
  const SourceSelector({
    required this.selectedTab,
    required this.onTabChanged,
    required this.onLoadNetwork,
    required this.onLoadFile,
    required this.onLoadAsset,
    this.initialNetworkUrl = kDefaultNetworkVideoUrl,
    this.fileExistsChecker,
    super.key,
  });

  /// Key for the network URL text field.
  static const Key networkUrlFieldKey = Key('source-network-url-field');

  /// Key for the local file path text field.
  static const Key filePathFieldKey = Key('source-file-path-field');

  /// Key for the Load source button.
  static const Key loadButtonKey = Key('source-load-button');

  /// Currently active source tab.
  final VideoSourceTab selectedTab;

  /// Callback invoked when the user switches tabs.
  final ValueChanged<VideoSourceTab> onTabChanged;

  /// Callback invoked when the user loads a validated network [Uri].
  final ValueChanged<Uri> onLoadNetwork;

  /// Callback invoked when the user loads a validated local file path.
  final ValueChanged<String> onLoadFile;

  /// Callback invoked when the user loads the bundled sample asset.
  final VoidCallback onLoadAsset;

  /// Initial URL populated in the network input field.
  final String initialNetworkUrl;

  /// Optional file-existence checker injected by tests.
  final bool Function(String path)? fileExistsChecker;

  @override
  State<SourceSelector> createState() => _SourceSelectorState();
}

class _SourceSelectorState extends State<SourceSelector> {
  late final TextEditingController _networkController;
  late final TextEditingController _fileController;
  String? _validationError;

  @override
  void initState() {
    super.initState();
    _networkController = TextEditingController(text: widget.initialNetworkUrl);
    _fileController = TextEditingController();
  }

  @override
  void didUpdateWidget(SourceSelector oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.selectedTab != widget.selectedTab) {
      _validationError = null;
    }
  }

  @override
  void dispose() {
    _networkController.dispose();
    _fileController.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final TextTheme textTheme = Theme.of(context).textTheme;

    return Card(
      margin: EdgeInsets.zero,
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: <Widget>[
            SegmentedButton<VideoSourceTab>(
              segments: const <ButtonSegment<VideoSourceTab>>[
                ButtonSegment<VideoSourceTab>(
                  value: VideoSourceTab.network,
                  icon: Icon(Icons.public),
                  label: Text('Network'),
                ),
                ButtonSegment<VideoSourceTab>(
                  value: VideoSourceTab.file,
                  icon: Icon(Icons.folder_open),
                  label: Text('Local File'),
                ),
                ButtonSegment<VideoSourceTab>(
                  value: VideoSourceTab.asset,
                  icon: Icon(Icons.video_file_outlined),
                  label: Text('Bundled Asset'),
                ),
              ],
              selected: <VideoSourceTab>{widget.selectedTab},
              onSelectionChanged: (Set<VideoSourceTab> selection) {
                if (selection.isNotEmpty) {
                  widget.onTabChanged(selection.first);
                }
              },
            ),
            const SizedBox(height: 12),
            switch (widget.selectedTab) {
              VideoSourceTab.network => Row(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: <Widget>[
                  Expanded(
                    child: TextField(
                      key: SourceSelector.networkUrlFieldKey,
                      controller: _networkController,
                      decoration: InputDecoration(
                        labelText: 'Network Video URL',
                        hintText: kDefaultNetworkVideoUrl,
                        errorText: _validationError,
                        border: const OutlineInputBorder(),
                        isDense: true,
                      ),
                      onSubmitted: (_) => _submitNetwork(),
                    ),
                  ),
                  const SizedBox(width: 12),
                  FilledButton.icon(
                    key: SourceSelector.loadButtonKey,
                    onPressed: _submitNetwork,
                    icon: const Icon(Icons.play_circle_outline),
                    label: const Text('Load'),
                  ),
                ],
              ),
              VideoSourceTab.file => Row(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: <Widget>[
                  Expanded(
                    child: TextField(
                      key: SourceSelector.filePathFieldKey,
                      controller: _fileController,
                      decoration: InputDecoration(
                        labelText: 'Local Video File Path',
                        hintText: '/path/to/video.mp4',
                        errorText: _validationError,
                        border: const OutlineInputBorder(),
                        isDense: true,
                      ),
                      onSubmitted: (_) => _submitFile(),
                    ),
                  ),
                  const SizedBox(width: 12),
                  FilledButton.icon(
                    key: SourceSelector.loadButtonKey,
                    onPressed: _submitFile,
                    icon: const Icon(Icons.folder_open),
                    label: const Text('Load'),
                  ),
                ],
              ),
              VideoSourceTab.asset => Row(
                children: <Widget>[
                  Expanded(
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.start,
                      children: <Widget>[
                        Text(
                          'Bundled sample clip: $kBundledAssetPath',
                          style: textTheme.bodyMedium?.copyWith(
                            fontWeight: FontWeight.w500,
                          ),
                        ),
                        const SizedBox(height: 2),
                        Text(
                          'VP8 video + Opus audio (WebM) — works offline '
                          'without proprietary codecs.',
                          style: textTheme.bodySmall,
                        ),
                      ],
                    ),
                  ),
                  const SizedBox(width: 12),
                  FilledButton.icon(
                    key: SourceSelector.loadButtonKey,
                    onPressed: widget.onLoadAsset,
                    icon: const Icon(Icons.play_circle_outline),
                    label: const Text('Load Asset'),
                  ),
                ],
              ),
            },
          ],
        ),
      ),
    );
  }

  void _submitNetwork() {
    final String? error = validateNetworkUrl(_networkController.text);
    setState(() {
      _validationError = error;
    });
    if (error == null) {
      widget.onLoadNetwork(Uri.parse(_networkController.text.trim()));
    }
  }

  void _submitFile() {
    final String? error = validateLocalFilePath(
      _fileController.text,
      fileExists: widget.fileExistsChecker,
    );
    setState(() {
      _validationError = error;
    });
    if (error == null) {
      widget.onLoadFile(_fileController.text.trim());
    }
  }
}
