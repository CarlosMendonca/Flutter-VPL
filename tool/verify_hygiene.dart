// Copyright 2026 Carlos Mendonça
// SPDX-License-Identifier: BSD-3-Clause

import 'dart:convert';
import 'dart:io';

/// Verifies license headers, personal-OSS sanitization hygiene, and optionally
/// local git identity / commit history cleanliness.
void main(List<String> args) {
  var checkGit = false;
  for (final String arg in args) {
    if (arg == '--check-git') {
      checkGit = true;
    } else if (arg == '--help' || arg == '-h') {
      stdout.writeln('Usage: dart run tool/verify_hygiene.dart [--check-git]');
      return;
    } else {
      stderr.writeln('Unknown argument: $arg');
      stderr.writeln('Usage: dart run tool/verify_hygiene.dart [--check-git]');
      exitCode = 2;
      return;
    }
  }

  final String? repoRoot = _gitRepoRoot();
  if (repoRoot == null) {
    stderr.writeln('ERROR: Not inside a git repository.');
    exitCode = 1;
    return;
  }

  final List<String> files = _listRepoFiles(repoRoot);
  final List<String> failures = <String>[];

  var headerCheckedCount = 0;
  var textScannedCount = 0;

  for (final String relativePath in files) {
    if (_isExcludedArtifactPath(relativePath)) {
      continue;
    }

    final File file = File('$repoRoot/$relativePath');
    if (!file.existsSync()) {
      continue;
    }

    if (_isKnownBinaryExtension(relativePath)) {
      continue;
    }

    final List<int> bytes = file.readAsBytesSync();
    if (_looksBinary(bytes)) {
      continue;
    }

    final String content;
    try {
      content = utf8.decode(bytes);
    } on FormatException {
      continue;
    }

    textScannedCount++;

    if (_requiresLicenseHeader(relativePath)) {
      headerCheckedCount++;
      _checkLicenseHeader(relativePath, content, failures);
    }

    _checkForbiddenPatterns(relativePath, content, failures);
  }

  if (checkGit) {
    _checkGitIdentityAndHistory(repoRoot, failures);
  }

  if (failures.isNotEmpty) {
    stderr.writeln('Hygiene verification FAILED (${failures.length} issues):');
    for (final String failure in failures) {
      stderr.writeln('  - $failure');
    }
    exitCode = 1;
    return;
  }

  stdout.writeln(
    'Hygiene verification passed '
    '($headerCheckedCount header-checked files, '
    '$textScannedCount text files scanned'
    '${checkGit ? ', git history checked' : ''}).',
  );
}

const String _expectedCopyright = 'Copyright 2026 Carlos Mendonça';
const String _expectedSpdx = 'SPDX-License-Identifier: BSD-3-Clause';
const int _headerWindowChars = 1200;

const Set<String> _binaryExtensions = <String>{
  '.a',
  '.bin',
  '.dill',
  '.dll',
  '.dylib',
  '.gif',
  '.gz',
  '.ico',
  '.jpeg',
  '.jpg',
  '.mp4',
  '.o',
  '.otf',
  '.pdf',
  '.png',
  '.so',
  '.ttf',
  '.webm',
  '.webp',
  '.woff',
  '.woff2',
  '.zip',
};

const Set<String> _trademarkDisclaimerFiles = <String>{
  'README.md',
  'THIRD_PARTY_NOTICES.md',
};

final RegExp _trademarkDisclaimerContext = RegExp(
  'trademark|affiliated|endorsed|sponsored',
  caseSensitive: false,
);

String _join(List<String> parts) => parts.join();

final List<_LeakRule> _leakRules = <_LeakRule>[
  _LeakRule(
    name: 'private key header',
    pattern: RegExp(
      _join(<String>['-----BEGIN ', '[A-Z0-9 ]*', 'PRIVATE KEY-----']),
    ),
  ),
  _LeakRule(
    name: 'GitHub personal access token',
    pattern: RegExp(_join(<String>['gh', 'p_'])),
  ),
  _LeakRule(
    name: 'GitHub fine-grained token',
    pattern: RegExp(_join(<String>['github_', 'pat_'])),
  ),
  _LeakRule(
    name: 'API key literal',
    pattern: RegExp(_join(<String>['AI', 'za[0-9A-Za-z_-]{35}'])),
  ),
  _LeakRule(
    name: 'hardcoded corporate home path',
    pattern: RegExp(_join(<String>['/usr/local/', 'google/home/'])),
  ),
  _LeakRule(
    name: 'hardcoded Linux home path',
    pattern: RegExp(_join(<String>['/home/', 'carlos'])),
  ),
  _LeakRule(
    name: 'hardcoded macOS home path',
    pattern: RegExp(_join(<String>['/Users/', 'carlos'])),
  ),
  _LeakRule(
    name: 'internal corporate domain',
    pattern: RegExp(
      _join(<String>['corp', r'\.google\.com']),
      caseSensitive: false,
    ),
  ),
  _LeakRule(
    name: 'internal monorepo reference',
    pattern: RegExp(_join(<String>['google', '3/']), caseSensitive: false),
  ),
  _LeakRule(
    name: 'corporate email address',
    pattern: RegExp(_join(<String>['@google', r'\.com']), caseSensitive: false),
  ),
  _LeakRule(
    name: 'upstream Flutter Authors attribution',
    pattern: RegExp(_join(<String>['The Flutter ', 'Authors'])),
  ),
  _LeakRule(
    name: 'corporate entity attribution (LLC)',
    pattern: RegExp(_join(<String>['Google ', 'LLC'])),
    allowTrademarkDisclaimer: true,
  ),
  _LeakRule(
    name: 'corporate entity attribution (Inc.)',
    pattern: RegExp(_join(<String>['Google ', r'Inc\.'])),
  ),
  _LeakRule(
    name: 'corporate CLA URL',
    pattern: RegExp(
      _join(<String>['cla', r'\.developers\.google\.com']),
      caseSensitive: false,
    ),
  ),
  _LeakRule(
    name: 'internal shortlink',
    pattern: RegExp(
      _join(<String>['(?<![a-zA-Z0-9_/.-])g', 'o/[a-z][a-z0-9_-]+']),
    ),
  ),
];

class _LeakRule {
  const _LeakRule({
    required this.name,
    required this.pattern,
    this.allowTrademarkDisclaimer = false,
  });

  final String name;
  final RegExp pattern;
  final bool allowTrademarkDisclaimer;
}

String? _gitRepoRoot() {
  final ProcessResult result = Process.runSync('git', <String>[
    'rev-parse',
    '--show-toplevel',
  ]);
  if (result.exitCode != 0) {
    return null;
  }
  final String root = (result.stdout as String).trim();
  return root.isEmpty ? null : root;
}

List<String> _listRepoFiles(String repoRoot) {
  final ProcessResult result = Process.runSync('git', <String>[
    'ls-files',
    '--cached',
    '--others',
    '--exclude-standard',
    '-z',
  ], workingDirectory: repoRoot);
  if (result.exitCode != 0) {
    throw ProcessException(
      'git',
      <String>['ls-files'],
      result.stderr as String,
      result.exitCode,
    );
  }
  final String raw = result.stdout as String;
  final List<String> paths =
      raw.split('\x00').where((String p) => p.isNotEmpty).toSet().toList()
        ..sort();
  return paths;
}

bool _isExcludedArtifactPath(String path) {
  return path.startsWith('build/') ||
      path.startsWith('example/build/') ||
      path.startsWith('.dart_tool/') ||
      path.startsWith('example/.dart_tool/') ||
      path.startsWith('linux/flutter/ephemeral/') ||
      path.startsWith('example/linux/flutter/ephemeral/');
}

bool _isKnownBinaryExtension(String path) {
  final int dotIndex = path.lastIndexOf('.');
  if (dotIndex < 0) {
    return false;
  }
  return _binaryExtensions.contains(path.substring(dotIndex).toLowerCase());
}

bool _looksBinary(List<int> bytes) {
  final int limit = bytes.length < 8192 ? bytes.length : 8192;
  for (var i = 0; i < limit; i++) {
    if (bytes[i] == 0) {
      return true;
    }
  }
  return false;
}

bool _requiresLicenseHeader(String path) {
  if (path.startsWith('example/linux/flutter/generated_')) {
    return false;
  }
  if (path == 'example/linux/flutter/CMakeLists.txt') {
    return false;
  }
  if (path == 'devenv.yaml' || path == 'mise.toml') {
    return true;
  }
  if (path.endsWith('.dart') ||
      path.endsWith('.h') ||
      path.endsWith('.cc') ||
      path.endsWith('.nix')) {
    return true;
  }
  final String baseName = path.split('/').last;
  if (baseName == 'CMakeLists.txt') {
    return true;
  }
  if (path.startsWith('.github/workflows/') &&
      (path.endsWith('.yml') || path.endsWith('.yaml'))) {
    return true;
  }
  return false;
}

void _checkLicenseHeader(String path, String content, List<String> failures) {
  final String headerWindow = content.length > _headerWindowChars
      ? content.substring(0, _headerWindowChars)
      : content;
  if (!headerWindow.contains(_expectedCopyright)) {
    failures.add('$path: missing "$_expectedCopyright" in file header');
  }
  if (!headerWindow.contains(_expectedSpdx)) {
    failures.add('$path: missing "$_expectedSpdx" in file header');
  }
}

void _checkForbiddenPatterns(
  String path,
  String content,
  List<String> failures,
) {
  final List<String> lines = const LineSplitter().convert(content);
  for (var i = 0; i < lines.length; i++) {
    final String line = lines[i];
    for (final _LeakRule rule in _leakRules) {
      if (!rule.pattern.hasMatch(line)) {
        continue;
      }
      if (rule.allowTrademarkDisclaimer &&
          _trademarkDisclaimerFiles.contains(path) &&
          _trademarkDisclaimerContext.hasMatch(line)) {
        continue;
      }
      failures.add('$path:${i + 1}: matched forbidden ${rule.name}');
    }
  }
}

void _checkGitIdentityAndHistory(String repoRoot, List<String> failures) {
  final RegExp corpEmail = RegExp(
    _join(<String>['@google', r'\.com']),
    caseSensitive: false,
  );
  final RegExp corpDomain = RegExp(
    _join(<String>['corp', r'\.google\.com']),
    caseSensitive: false,
  );

  final ProcessResult configResult = Process.runSync('git', <String>[
    'config',
    '--local',
    'user.email',
  ], workingDirectory: repoRoot);
  final String localEmail = configResult.exitCode == 0
      ? (configResult.stdout as String).trim()
      : '';
  if (localEmail.isEmpty) {
    failures.add(
      'git config --local user.email is unset; configure a personal or '
      'GitHub noreply email.',
    );
  } else if (corpEmail.hasMatch(localEmail) ||
      corpDomain.hasMatch(localEmail)) {
    failures.add(
      'git config --local user.email uses a corporate email ($localEmail).',
    );
  }

  final ProcessResult logResult = Process.runSync('git', <String>[
    'log',
    '--format=%ae%n%ce',
  ], workingDirectory: repoRoot);
  if (logResult.exitCode != 0) {
    failures.add(
      'Failed to inspect git log emails: ${(logResult.stderr as String).trim()}',
    );
    return;
  }

  final Set<String> offendingEmails = <String>{};
  for (final String rawLine in const LineSplitter().convert(
    logResult.stdout as String,
  )) {
    final String email = rawLine.trim();
    if (email.isEmpty) {
      continue;
    }
    if (corpEmail.hasMatch(email) || corpDomain.hasMatch(email)) {
      offendingEmails.add(email);
    }
  }

  if (offendingEmails.isNotEmpty) {
    final List<String> sorted = offendingEmails.toList()..sort();
    failures.add(
      'git log contains corporate commit email(s): ${sorted.join(', ')}',
    );
  }
}
