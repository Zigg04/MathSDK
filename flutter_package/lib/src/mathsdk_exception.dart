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

/// Thrown by `integralSteps` and `integralWithSteps` when the definite
/// integral diverges, with the steps that show where and why.
///
/// Its [status] is [MathSdkStatus.MATHSDK_STATUS_DOMAIN_ERROR], as for an
/// integrand that is not real on part of the interval, which throws a plain
/// [MathSdkException]. The `steps` getter parses [stepsJson].
final class MathSdkDivergentIntegralException extends MathSdkException {
  const MathSdkDivergentIntegralException({
    required super.message,
    required this.stepsJson,
  }) : super(status: MathSdkStatus.MATHSDK_STATUS_DOMAIN_ERROR);

  /// A JSON array like the one `integralSteps` returns, ending with the rule
  /// `integral_diverges`.
  final String stepsJson;
}
