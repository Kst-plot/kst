//! Numeric arrays and binary attachments (devel-docs/ipc_protocol.md, section 9).

use serde_json::{json, Value};

use crate::{Error, Result};

/// An element type kst takes as it is: the protocol's dtypes, always little-endian.
pub trait Element: Copy {
    /// The protocol's name for it, e.g. `"f8"`.
    const DTYPE: &'static str;
    fn put_le(self, out: &mut Vec<u8>);
    /// The value as `f64` (for converting to another dtype).
    fn to_f64(self) -> f64;
}

macro_rules! element {
    ($t:ty, $name:expr) => {
        impl Element for $t {
            const DTYPE: &'static str = $name;
            fn put_le(self, out: &mut Vec<u8>) {
                out.extend_from_slice(&self.to_le_bytes());
            }
            fn to_f64(self) -> f64 {
                self as f64
            }
        }
    };
}

element!(f64, "f8");
element!(f32, "f4");
element!(i64, "i8");
element!(i32, "i4");
element!(i16, "i2");
element!(i8, "i1");
element!(u64, "u8");
element!(u32, "u4");
element!(u16, "u2");
element!(u8, "u1");

fn dtype_size(dtype: &str) -> Option<usize> {
    match dtype {
        "f8" | "i8" | "u8" => Some(8),
        "f4" | "i4" | "u4" => Some(4),
        "i2" | "u2" => Some(2),
        "i1" | "u1" => Some(1),
        _ => None,
    }
}

/// Numbers to send to kst or read from it: a dtype, a shape (outermost first, C
/// order) and the little-endian bytes.
///
/// A matrix's values have shape `[height, width]`; row 0 is at the matrix's
/// `y_min`, i.e. at the bottom of a plot.
#[derive(Debug, Clone, PartialEq)]
pub struct Array {
    dtype: String,
    shape: Vec<usize>,
    bytes: Vec<u8>,
}

impl Array {
    /// A 1-D array (vector values).
    pub fn from_slice<T: Element>(values: &[T]) -> Array {
        let mut bytes = Vec::with_capacity(std::mem::size_of_val(values));
        for &v in values {
            v.put_le(&mut bytes);
        }
        Array { dtype: T::DTYPE.into(), shape: vec![values.len()], bytes }
    }

    /// A 2-D array of `height` rows of `width` values each (matrix values, row 0 at
    /// the bottom). `values.len()` must be `height * width`.
    pub fn from_rows<T: Element>(values: &[T], height: usize, width: usize) -> Result<Array> {
        if height.checked_mul(width) != Some(values.len()) {
            return Err(Error::InvalidArgument(format!(
                "{} values do not make {} rows of {}",
                values.len(),
                height,
                width
            )));
        }
        let mut a = Array::from_slice(values);
        a.shape = vec![height, width];
        Ok(a)
    }

    /// An array from raw little-endian bytes of a protocol dtype.
    pub fn from_bytes(dtype: &str, shape: Vec<usize>, bytes: Vec<u8>) -> Result<Array> {
        let size = dtype_size(dtype).ok_or_else(|| Error::InvalidArgument(format!("unknown dtype {:?}", dtype)))?;
        let count = shape.iter().try_fold(1usize, |a, &n| a.checked_mul(n));
        if count.and_then(|c| c.checked_mul(size)) != Some(bytes.len()) {
            return Err(Error::InvalidArgument(format!(
                "shape {:?} of {} needs a different number of bytes than {}",
                shape,
                dtype,
                bytes.len()
            )));
        }
        Ok(Array { dtype: dtype.into(), shape, bytes })
    }

    pub fn dtype(&self) -> &str {
        &self.dtype
    }

    pub fn shape(&self) -> &[usize] {
        &self.shape
    }

    pub fn bytes(&self) -> &[u8] {
        &self.bytes
    }

    pub fn into_bytes(self) -> Vec<u8> {
        self.bytes
    }

    /// Number of elements.
    pub fn len(&self) -> usize {
        self.shape.iter().product()
    }

    pub fn is_empty(&self) -> bool {
        self.len() == 0
    }

    /// The values as `f64`, in C order, whatever the dtype.
    pub fn to_f64(&self) -> Vec<f64> {
        fn conv<const N: usize>(bytes: &[u8], f: impl Fn([u8; N]) -> f64) -> Vec<f64> {
            bytes.chunks_exact(N).map(|c| f(c.try_into().unwrap())).collect()
        }
        let b = &self.bytes;
        match self.dtype.as_str() {
            "f8" => conv(b, f64::from_le_bytes),
            "f4" => conv(b, |x| f32::from_le_bytes(x) as f64),
            "i8" => conv(b, |x| i64::from_le_bytes(x) as f64),
            "i4" => conv(b, |x| i32::from_le_bytes(x) as f64),
            "i2" => conv(b, |x| i16::from_le_bytes(x) as f64),
            "i1" => conv(b, |x: [u8; 1]| x[0] as i8 as f64),
            "u8" => conv(b, |x| u64::from_le_bytes(x) as f64),
            "u4" => conv(b, |x| u32::from_le_bytes(x) as f64),
            "u2" => conv(b, |x| u16::from_le_bytes(x) as f64),
            "u1" => conv(b, |x: [u8; 1]| x[0] as f64),
            _ => Vec::new(),
        }
    }

    pub(crate) fn reference(&self, index: usize) -> Value {
        json!({"$blob": index, "dtype": self.dtype, "shape": self.shape})
    }

    /// The array a blob reference in a reply stands for.
    pub(crate) fn from_reference(reference: &Value, blobs: &[Vec<u8>]) -> Option<Array> {
        let index = reference.get("$blob")?.as_u64()? as usize;
        let dtype = reference.get("dtype")?.as_str()?;
        let shape: Vec<usize> =
            reference.get("shape")?.as_array()?.iter().map(|d| d.as_u64().map(|n| n as usize)).collect::<Option<_>>()?;
        Array::from_bytes(dtype, shape, blobs.get(index)?.clone()).ok()
    }
}

/// Arrays sent with one request (or batch): [`Attachments::add`] returns the JSON that
/// stands for the array in the request's params.
///
/// ```no_run
/// use kstrs::{json, Array, Attachments, Client};
///
/// let mut k = Client::connect()?;
/// let mut att = Attachments::new();
/// let values = att.add(Array::from_slice(&[1.0, 2.0, 3.0]));
/// let reply = k.request_attached("object.create",
///     json!({"type": "editable_vector", "props": {"values": values}}), att)?;
/// # Ok::<(), kstrs::Error>(())
/// ```
#[derive(Debug, Default, Clone)]
pub struct Attachments {
    pub(crate) arrays: Vec<Array>,
}

impl Attachments {
    pub fn new() -> Attachments {
        Attachments::default()
    }

    /// Adds an array; returns its blob reference, to put in the params.
    pub fn add(&mut self, array: Array) -> Value {
        let r = array.reference(self.arrays.len());
        self.arrays.push(array);
        r
    }

    pub fn len(&self) -> usize {
        self.arrays.len()
    }

    pub fn is_empty(&self) -> bool {
        self.arrays.is_empty()
    }
}

/// A result with the binary attachments of its reply.
#[derive(Debug, Clone, Default)]
pub struct Reply {
    /// The request's result.
    pub result: Value,
    blobs: Vec<Vec<u8>>,
}

impl Reply {
    pub(crate) fn new(result: Value, blobs: Vec<Vec<u8>>) -> Reply {
        Reply { result, blobs }
    }

    /// The array a blob reference somewhere in `result` stands for.
    pub fn array(&self, reference: &Value) -> Option<Array> {
        Array::from_reference(reference, &self.blobs)
    }
}

/// Appends the blob area for these arrays (section 9.1).
pub(crate) fn encode_blobs(arrays: &[Array], out: &mut Vec<u8>) {
    for a in arrays {
        out.extend_from_slice(&(a.bytes.len() as u64).to_le_bytes());
        out.extend_from_slice(&a.bytes);
        out.resize(out.len() + (8 - a.bytes.len() % 8) % 8, 0);
    }
}

pub(crate) fn blob_area_size(arrays: &[Array]) -> usize {
    arrays.iter().map(|a| 8 + (a.bytes.len() + 7) / 8 * 8).sum()
}

/// Splits a blob area into blobs.
pub(crate) fn decode_blobs(mut area: &[u8]) -> Option<Vec<Vec<u8>>> {
    let mut blobs = Vec::new();
    while !area.is_empty() {
        if area.len() < 8 {
            return None;
        }
        let n = u64::from_le_bytes(area[..8].try_into().unwrap()) as usize;
        area = &area[8..];
        let padded = n.checked_add(7)? / 8 * 8;
        if padded > area.len() {
            return None;
        }
        blobs.push(area[..n].to_vec());
        area = &area[padded..];
    }
    Some(blobs)
}
