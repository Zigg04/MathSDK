import 'bindings_generated.dart';

/// Thrown when a MathSDK native call returns a non-OK [MathSdkStatus].
final class MathSdkException implements Exception {
  const MathSdkException({required this.status, required this.message});

  /// The native status code that triggered this exception.
  final MathSdkStatus status;

  /// A human-readable description of the failure.
  final String message;

  @override
  String toString() => 'MathSdkException(${status.name}): $message';
}

/// Thrown by a `*Steps` or `*WithSteps` call when there is no answer, with the
/// steps that show why: a system without a solution, a matrix without an inverse
/// or an integral that diverges.
///
/// Its [status] is [MathSdkStatus.MATHSDK_STATUS_DOMAIN_ERROR]. The `steps` getter
/// parses [stepsJson].
final class MathSdkNoAnswerException extends MathSdkException {
  const MathSdkNoAnswerException({
    required super.message,
    required this.stepsJson,
  }) : super(status: MathSdkStatus.MATHSDK_STATUS_DOMAIN_ERROR);

  /// A JSON array like the one the call returns when there is an answer.
  final String stepsJson;
}

/// Thrown by `integralSteps` and `integralWithSteps` when the definite
/// integral diverges, with the steps that show where and why, which end with the
/// rule `integral_diverges`.
///
/// An integrand that is not real on part of the interval throws a plain
/// [MathSdkException] with the same [status].
final class MathSdkDivergentIntegralException extends MathSdkNoAnswerException {
  const MathSdkDivergentIntegralException({
    required super.message,
    required super.stepsJson,
  });
}
